#pragma once

#include <QByteArray>
#include <QColor>
#include <QIcon>
#include <QList>
#include <QString>

#include <memory>

class QPainter;
class QRect;

namespace Ladybird {

// The icon of a panel is a name from the Lucide set after this prefix, an emoji or a few letters. If it is empty, the
// panel shows the initial of its name.
inline constexpr QLatin1StringView LUCIDE_PREFIX { "lucide:" };

class LucideIcons {
public:
    struct Icon {
        QString name;
        QStringList tags;
        // The elements inside the <svg> element.
        QByteArrayView contents;
    };

    // Loads the set, or returns the one loaded for as long as something else holds it.
    static std::shared_ptr<LucideIcons const> load();

    // The icons that suit a panel best come first.
    QList<Icon> const& icons() const { return m_icons; }
    Icon const* find(QStringView name) const;
    // Returns the names of the icons whose name or tags match, best matches first.
    QStringList search(QString const& query) const;

private:
    QByteArray m_data;
    QList<Icon> m_icons;
};

void paint_panel_icon(QPainter&, QRect const&, QString const& icon, QString const& panel_name, QColor const&);
// Returns a null icon unless the panel uses one from the set.
QIcon create_panel_icon(QString const& icon, QColor const&, qreal device_pixel_ratio);

}
