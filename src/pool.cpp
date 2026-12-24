// SPDX-License-Identifier: GPL-3.0-or-later
#include "pool.h"
#include "decoder.h"

#include <QDataStream>
#include <QIODevice>
#include <algorithm>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

extern char **environ;

Pool::Pool(int most, QObject *parent)
    : QObject(parent)
    , m_most(most)
{
    m_clock.setInterval(1000);
    connect(&m_clock, &QTimer::timeout, this, &Pool::look);
}

Pool::~Pool() = default;

Pool::Worker::~Worker()
{
    notifier.reset();
    if (socket >= 0)
        close(socket);
    if (pid > 0) {
        kill(pid, SIGKILL);
        waitpid(pid, nullptr, 0);
    }
}

Pool::Worker *Pool::start()
{
    int ends[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, ends))
        return nullptr;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (ends[1] == Decoder::Socket) { // dup2 to itself would leave it closed on exec
        const int other = fcntl(ends[1], F_DUPFD_CLOEXEC, Decoder::Socket + 1);
        close(ends[1]);
        ends[1] = other;
    }
    posix_spawn_file_actions_adddup2(&actions, ends[1], Decoder::Socket);
    char name[] = "vitro-images", flag[] = "--decoder";
    char *arguments[] = {name, flag, nullptr};
    auto worker = std::make_unique<Worker>();
    const int wrong = posix_spawn(&worker->pid, "/proc/self/exe", &actions, nullptr, arguments, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(ends[1]);
    worker->socket = ends[0];
    if (wrong) {
        worker->pid = 0;
        return nullptr;
    }
    worker->notifier = std::make_unique<QSocketNotifier>(ends[0], QSocketNotifier::Read);
    Worker *raw = worker.get();
    connect(raw->notifier.get(), &QSocketNotifier::activated, this, [this, raw] { read(raw); });
    raw->since.start();
    m_workers.push_back(std::move(worker));
    m_clock.start();
    return raw;
}

void Pool::warm()
{
    if (m_workers.empty())
        start();
}

quint64 Pool::ask(QVariantMap job, Need need, Done done)
{
    job[u"id"_s] = ++m_last;
    QByteArray bytes;
    QDataStream asked(&bytes, QIODevice::WriteOnly);
    asked << job;
    m_queue.push_back(std::make_unique<Job>(Job{m_last, bytes, need, std::move(done)}));
    dispatch();
    return m_last;
}

void Pool::cancel(quint64 id)
{
    std::erase_if(m_queue, [&](const auto &job) { return job->id == id; });
    for (const auto &worker : m_workers)
        if (worker->job && worker->job->id == id)
            worker->unwanted = true;
}

void Pool::hurry(quint64 id)
{
    for (const auto &job : m_queue)
        if (job->id == id)
            job->need = Now;
    dispatch();
}

void Pool::stop()
{
    m_queue.clear();
    m_workers.clear();
    m_clock.stop();
}

void Pool::dispatch()
{
    while (!m_queue.empty()) {
        // the first of the most needed
        const auto next = std::ranges::min_element(m_queue, {}, [](const auto &job) { return job->need; });
        auto idle = std::ranges::find_if(m_workers, [](const auto &worker) { return !worker->job; });
        const int busy = int(std::ranges::count_if(m_workers, [](const auto &worker) { return bool(worker->job); }));
        if ((*next)->need != Now && busy >= qMax(1, m_most - 1))
            return; // one is kept for what somebody waits for
        Worker *worker = idle == m_workers.end() ? nullptr : idle->get();
        if (!worker && int(m_workers.size()) >= m_most) {
            const auto lost = std::ranges::find_if(m_workers, [](const auto &worker) { return worker->unwanted; });
            if ((*next)->need != Now || lost == m_workers.end())
                return;
            m_workers.erase(lost);
        }
        if (!worker)
            worker = start();
        std::unique_ptr<Job> job = std::move(*next);
        m_queue.erase(next);
        if (!worker) {
            QTimer::singleShot(0, this, [done = job->done] { done({{u"wrong"_s, u"broken"_s}}, {}); });
            continue;
        }
        worker->unwanted = false;
        worker->since.start();
        const bool sent = send(worker->socket, job->bytes.constData(), job->bytes.size(), MSG_NOSIGNAL) == job->bytes.size();
        worker->job = std::move(job);
        if (!sent)
            QTimer::singleShot(0, this, [this, worker] { lose(worker, u"broken"_s); });
        else
            m_clock.start();
    }
}

void Pool::read(Worker *worker)
{
    QByteArray in(1 << 18, Qt::Uninitialized);
    iovec bytes{in.data(), size_t(in.size())};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
    msghdr message{};
    message.msg_iov = &bytes;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof control;
    const ssize_t got = recvmsg(worker->socket, &message, MSG_CMSG_CLOEXEC | MSG_DONTWAIT);
    if (got < 0 && (errno == EAGAIN || errno == EINTR))
        return;
    int fd = -1;
    if (const cmsghdr *header = got > 0 ? CMSG_FIRSTHDR(&message) : nullptr; header && header->cmsg_level == SOL_SOCKET && header->cmsg_type == SCM_RIGHTS)
        memcpy(&fd, CMSG_DATA(header), sizeof fd);
    if (got <= 0 || !worker->job) {
        if (fd >= 0)
            close(fd);
        lose(worker, u"broken"_s);
        return;
    }
    QVariantMap about;
    QDataStream answered(QByteArray::fromRawData(in.constData(), got));
    answered >> about;

    // Nothing that comes from there is believed: a hostile file may have taken over the process.
    QList<QImage> levels;
    if (fd >= 0) {
        const qint64 size = lseek(fd, 0, SEEK_END);
        const bool sealed = (fcntl(fd, F_GET_SEALS) & (F_SEAL_SHRINK | F_SEAL_WRITE)) == (F_SEAL_SHRINK | F_SEAL_WRITE);
        void *memory = size > 0 && sealed ? mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
        close(fd);
        if (memory != MAP_FAILED) {
            const std::shared_ptr<uchar> hold(static_cast<uchar *>(memory), [size](uchar *p) { munmap(p, size); });
            for (const QVariant &one : about[u"sheets"_s].toList()) {
                const QVariantMap sheet = one.toMap();
                const qint64 at = sheet[u"at"_s].toLongLong(), line = sheet[u"line"_s].toLongLong(), w = sheet[u"width"_s].toInt(), h = sheet[u"height"_s].toInt();
                if (w < 1 || h < 1 || at < 0 || at % 4 || line < w * 4 || line % 4 || line > size || h > (size - at) / line)
                    break;
                levels.append(QImage(hold.get() + at, w, h, line, sheet[u"alpha"_s].toBool() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32, [](void *p) { delete static_cast<std::shared_ptr<uchar> *>(p); }, new std::shared_ptr<uchar>(hold)));
            }
        }
    }
    about.remove(u"sheets"_s);
    const std::unique_ptr<Job> job = std::move(worker->job);
    const bool unwanted = worker->unwanted;
    worker->unwanted = false;
    worker->since.start();
    dispatch();
    if (!unwanted)
        job->done(about, levels);
}

void Pool::lose(Worker *worker, const QString &why)
{
    const auto it = std::ranges::find_if(m_workers, [&](const auto &one) { return one.get() == worker; });
    if (it == m_workers.end())
        return;
    const std::unique_ptr<Job> job = std::move(worker->job);
    const bool unwanted = worker->unwanted;
    // it may be on the stack, of its own notifier
    worker->notifier->setEnabled(false);
    worker->notifier.release()->deleteLater();
    m_workers.erase(it);
    dispatch();
    if (job && !unwanted)
        job->done({{u"wrong"_s, why}}, {});
}

void Pool::look()
{
    for (bool again = true; again;) {
        again = false;
        for (const auto &worker : m_workers)
            if (worker->job && worker->since.elapsed() > limit) {
                lose(worker.get(), u"slow"_s);
                again = true;
                break;
            }
    }
    // one stays for the next image
    for (auto it = m_workers.begin(); it != m_workers.end() && m_workers.size() > 1;)
        it = !(*it)->job && (*it)->since.elapsed() > 5000 ? m_workers.erase(it) : it + 1;
    if (std::ranges::none_of(m_workers, [](const auto &worker) { return bool(worker->job); }) && m_workers.size() <= 1)
        m_clock.stop();
}
