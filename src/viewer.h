// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "folder.h"
#include "plasma.h"
#include "pool.h"
#include "recipe.h"

#include <QHash>
#include <QUrl>

// The image that is open, those beside it, what is done to them, and their files.
class Viewer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_PROPERTY(Folder *folder READ folder CONSTANT)
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(QString name READ name NOTIFY pathChanged)
    Q_PROPERTY(QUrl url READ url NOTIFY pathChanged)
    Q_PROPERTY(int index READ index NOTIFY indexChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY pictureChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY pictureChanged)
    Q_PROPERTY(QString wrong READ wrong NOTIFY pictureChanged)
    Q_PROPERTY(QSize size READ size NOTIFY pictureChanged) // of what is seen, with what was done to it
    Q_PROPERTY(bool moving READ moving NOTIFY pictureChanged)
    Q_PROPERTY(bool playing READ playing WRITE setPlaying NOTIFY playingChanged)
    Q_PROPERTY(bool seen MEMBER m_seen WRITE setSeen NOTIFY seenChanged) // the window is on the screen
    Q_PROPERTY(int limited READ limited NOTIFY pictureChanged) // percent of its size, when all of it would take too much memory
    Q_PROPERTY(bool changed READ changed NOTIFY recipeChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY recipeChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY recipeChanged)
    Q_PROPERTY(int pending READ pending NOTIFY recipeChanged) // images with changes that weren't saved
    Q_PROPERTY(bool canReplace READ canReplace NOTIFY pictureChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY savingChanged)
    Q_PROPERTY(QVariantMap info READ info NOTIFY infoChanged)
    Q_PROPERTY(bool asksInfo MEMBER m_asksInfo WRITE setAsksInfo NOTIFY infoChanged)

public:
    explicit Viewer(QObject *parent = nullptr);
    ~Viewer() override;

    struct Shown {
        QList<QImage> levels;
        QSize whole; // of the upright original
        Recipe recipe;
        bool vector = false;
    };
    Shown shown() const;

    Folder *folder() { return &m_folder; }
    Pool *pool() { return &m_pool; }
    QString path() const { return m_path; }
    QString name() const { return m_path.section(u'/', -1); }
    QUrl url() const { return m_path.isEmpty() ? QUrl() : QUrl::fromLocalFile(m_path); }
    int index() const { return m_index; }
    bool ready() const;
    bool loading() const;
    QString wrong() const;
    QSize size() const;
    bool moving() const;
    bool playing() const { return m_playing; }
    void setPlaying(bool on);
    void setSeen(bool on);
    int limited() const;
    bool changed() const { return recipe() != Recipe(); }
    bool canUndo() const { return m_edits.value(m_path).at > 0; }
    bool canRedo() const;
    int pending() const;
    bool canReplace() const;
    bool saving() const { return m_saving; }
    QVariantMap info() const { return m_info; }
    void setAsksInfo(bool on);
    Recipe recipe() const;
    void setBox(QSize box) { m_box = box; } // the pixels of the largest screen

    Q_INVOKABLE void open(const QUrl &url); // an image or a folder
    void openPath(const QString &path);
    Q_INVOKABLE void go(int index);
    Q_INVOKABLE void step(int by, bool around = false);
    Q_INVOKABLE void reload();
    void sharpen(double scale); // the view needs this many pixels for each one of the original

    Q_INVOKABLE void turn(int quarters);
    Q_INVOKABLE void mirror(bool vertical);
    Q_INVOKABLE void cut(const QRectF &seen); // parts of what is seen
    Q_INVOKABLE void undo() { move(-1); }
    Q_INVOKABLE void redo() { move(1); }
    Q_INVOKABLE void discard();
    Q_INVOKABLE void save(const QString &name = {}); // over the original, or with another name beside it
    Q_INVOKABLE QString freeName(const QString &suffix) const;
    Q_INVOKABLE QStringList kinds() const; // to save as, the best one first
    Q_INVOKABLE bool exists(const QString &name) const;

    Q_INVOKABLE void trash(const QString &path);
    Q_INVOKABLE void untrash();
    Q_INVOKABLE void setWallpaper(); // of the desktop, on every screen
    Q_INVOKABLE void unsetWallpaper(); // the one before comes back
    Q_INVOKABLE void copy();
    Q_INVOKABLE void copyPath();
    Q_INVOKABLE QVariantList programs(); // that open this image
    Q_INVOKABLE void openWith(const QString &id);
    Q_INVOKABLE void reveal();

Q_SIGNALS:
    void pathChanged();
    void indexChanged();
    void pictureChanged(); // there are other pixels
    void playingChanged();
    void seenChanged();
    void recipeChanged();
    void turned(int quarters);
    void mirrored(bool vertical);
    void cutOut(const QRectF &seen);
    void savingChanged();
    void infoChanged();
    void saved(const QString &name, bool copy);
    void trashed(const QString &name);
    void restored(const QString &path);
    void wallpaperSet(const QString &name);
    void wallpaperUnset();
    void copied();
    void failed(const QString &what); // unwritable, exists, changed, metadata, trash, restore, copy, wallpaper, or as in wrong

private:
    struct Entry {
        qint64 modified = 0;
        QVariantMap about;
        QList<QImage> fit, full;
        quint64 job = 0, fullJob = 0;
        double asked = 0; // the scale of the full one
        bool stale = false; // another program wrote the file
    };
    struct Edits {
        QList<Recipe> steps{Recipe()};
        int at = 0;
    };
    Entry &load(const QString &path, Pool::Need need);
    void around(); // loads what comes next, and forgets what is far
    void change(const Recipe &recipe);
    void move(int by);
    void listed();
    void play();
    void frame();
    void askInfo();
    void hang(const QString &file, const QString &name);
    void whenFull(std::function<void(const QList<QImage> &)> then);
    qint64 most() const;

    Pool m_pool{3}, m_reel{1}; // the one of what moves goes on where it was
    Folder m_folder;
    QString m_path;
    int m_index = -1, m_way = 1;
    QSize m_box{1920, 1080};
    QHash<QString, Entry> m_entries;
    QHash<QString, Edits> m_edits;
    bool m_playing = true, m_seen = true, m_saving = false, m_asksInfo = false, m_rolling = false;
    QTimer m_beat;
    QList<QImage> m_frame, m_nextFrame;
    int m_wait = 0;
    bool m_due = false;
    QVariantMap m_info;
    quint64 m_infoJob = 0;
    struct {
        QString from, to;
    } m_trash;
    QList<Plasma::Wallpaper> m_wallpapers; // the ones before, for each screen
    bool m_hanging = false;
};
