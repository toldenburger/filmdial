#pragma once

#include <QAbstractListModel>
#include <QSet>
#include <QStringList>

class Thumbnailer;

// The RAFs to try recipes on, for the strip under the preview. A folder can
// hold thousands, so a picture is asked for only when its place in the strip
// is on screen.
class RawStrip : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role { PathRole = Qt::UserRole + 1, PictureRole };

    explicit RawStrip(Thumbnailer *thumbs, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_raws.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_raws.size(); }
    int indexOf(const QString &raf) const { return m_raws.indexOf(raf); }
    QString at(int index) const { return m_raws.value(index); }
    // Leaves the strip alone, and where it's scrolled to, when nothing changed.
    void setRaws(const QStringList &raws);

signals:
    void countChanged();

private:
    void ask();

    Thumbnailer *m_thumbs;
    QStringList m_raws;
    mutable QSet<QString> m_wanted;  // on screen, without a picture yet
};
