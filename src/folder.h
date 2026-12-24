// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QSet>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

// The images of one folder, in order, and kept up to date.
class Folder : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(QString name READ name NOTIFY pathChanged)
    Q_PROPERTY(bool listed READ listed NOTIFY changed)
    Q_PROPERTY(QString order READ order WRITE setOrder NOTIFY orderChanged)
    Q_PROPERTY(bool backwards READ backwards WRITE setBackwards NOTIFY orderChanged)

public:
    enum Role { PathRole = Qt::UserRole + 1, NameRole, ModifiedRole, BytesRole };
    struct Item {
        QString path, name;
        qint64 modified = 0, bytes = 0;
        QString kind;
        bool operator==(const Item &) const = default;
    };

    explicit Folder(QObject *parent = nullptr);
    static QSet<QString> suffixes(); // that the installed plugins read
    static void sort(QList<Item> &items, const QString &order, bool backwards);

    void open(const QString &dir, const QString &keep = {}); // "keep" is listed even when its name says that it isn't an image
    int count() const { return int(m_items.size()); }
    QString path() const { return m_path; }
    QString name() const;
    bool listed() const { return m_listed; }
    QString order() const { return m_order; }
    void setOrder(const QString &order);
    bool backwards() const { return m_backwards; }
    void setBackwards(bool on);
    Q_INVOKABLE int find(const QString &path) const;
    QString at(int row) const { return row >= 0 && row < count() ? m_items.at(row).path : QString(); }
    const QList<Item> &items() const { return m_items; }

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

public Q_SLOTS:
    void refresh();

Q_SIGNALS:
    void pathChanged();
    void changed(); // which images there are, or their order
    void touched(const QString &path); // another program wrote it
    void orderChanged();

private:
    void merge(QList<Item> items);

    QString m_path, m_keep, m_order = QStringLiteral("name");
    QList<Item> m_items;
    bool m_listed = false, m_backwards = false;
    int m_turn = 0; // of the listings, the last one counts
    QFileSystemWatcher m_watcher;
    QTimer m_wait;
};
