// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QSocketNotifier>
#include <QTimer>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <vector>

// The helper processes that open files, and what waits for them. Lives in the thread of the window.
class Pool : public QObject
{
    Q_OBJECT

public:
    enum Need { Now, Soon, Someday }; // what is on the screen, what comes next, thumbnails
    using Done = std::function<void(const QVariantMap &about, const QList<QImage> &levels)>; // about has "wrong" when it didn't work

    explicit Pool(int most, QObject *parent = nullptr);
    ~Pool() override;
    void warm(); // start one, to be ready when the first file is known
    quint64 ask(QVariantMap job, Need need, Done done);
    void cancel(quint64 id); // then nothing is answered
    void hurry(quint64 id); // it is needed now
    void stop(); // forget everything and end the processes

    int limit = 60000; // ms for one job, before its process is ended
    int running() const { return int(m_workers.size()); }

private:
    struct Job {
        quint64 id;
        QByteArray bytes;
        Need need;
        Done done;
    };
    struct Worker {
        ~Worker();
        int pid = 0, socket = -1;
        std::unique_ptr<QSocketNotifier> notifier;
        std::unique_ptr<Job> job;
        QElapsedTimer since;
        bool unwanted = false;
    };
    Worker *start();
    void dispatch();
    void read(Worker *worker);
    void lose(Worker *worker, const QString &why);
    void look(); // for what takes too long, and for who has nothing to do

    const int m_most;
    quint64 m_last = 0;
    std::vector<std::unique_ptr<Job>> m_queue;
    std::vector<std::unique_ptr<Worker>> m_workers;
    QTimer m_clock;
};
