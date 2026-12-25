#include "rawstrip.h"

#include <QFileInfo>
#include <QUrl>

#include "thumbnailer.h"

RawStrip::RawStrip(Thumbnailer *thumbs, QObject *parent) : QAbstractListModel(parent), m_thumbs(thumbs) {
    connect(thumbs, &Thumbnailer::ready, this, [this](const QString &raf) {
        if (const int i = indexOf(raf); i >= 0)
            emit dataChanged(index(i), index(i), {PictureRole});
    });
}

QHash<int, QByteArray> RawStrip::roleNames() const {
    return {{PathRole, "path"}, {PictureRole, "picture"}};
}

QVariant RawStrip::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_raws.size())
        return {};
    const QString &raf = m_raws[index.row()];
    if (role == PathRole)
        return raf;
    if (role != PictureRole)
        return {};
    // As shot is the preview inside the RAF: a JPEG beside it may be a
    // conversion with another recipe.
    if (m_thumbs->has(raf))
        return QUrl::fromLocalFile(m_thumbs->previewFor(raf)).toString();
    // Asked for together, once the view has laid out everything on screen.
    if (m_wanted.isEmpty())
        QMetaObject::invokeMethod(const_cast<RawStrip *>(this), &RawStrip::ask, Qt::QueuedConnection);
    m_wanted.insert(raf);
    return QString();
}

void RawStrip::ask() {
    m_thumbs->makeFirst(QStringList(m_wanted.begin(), m_wanted.end()));
    m_wanted.clear();
}

void RawStrip::setRaws(const QStringList &raws) {
    if (raws == m_raws)
        return;
    beginResetModel();
    m_raws = raws;
    endResetModel();
    emit countChanged();
}
