#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/PanelIcons.h>

#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QPainter>
#include <QPixmapCache>

#include <algorithm>

namespace Ladybird {

static constexpr int PANEL_ICON_SIZE = 18;
static constexpr int PANEL_MENU_ICON_SIZE = 16;
static constexpr int PANEL_ICON_FONT_SIZE = 15;

std::shared_ptr<LucideIcons const> LucideIcons::load()
{
    static std::weak_ptr<LucideIcons const> s_loaded;
    if (auto loaded = s_loaded.lock())
        return loaded;

    auto icons = std::make_shared<LucideIcons>();
    if (QFile file(":/Icons/Lucide/icons.tsv"); file.open(QIODevice::ReadOnly))
        icons->m_data = file.readAll();
    QByteArrayView rest = icons->m_data;
    while (!rest.isEmpty()) {
        auto end = rest.indexOf('\n');
        auto line = end < 0 ? rest : rest.first(end);
        rest = end < 0 ? QByteArrayView {} : rest.sliced(end + 1);
        auto name_end = line.indexOf('\t');
        auto tags_end = line.indexOf('\t', name_end + 1);
        if (line.startsWith('#') || name_end < 0 || tags_end < 0)
            continue;
        icons->m_icons.append({
            QString::fromLatin1(line.first(name_end)),
            QString::fromUtf8(line.sliced(name_end + 1, tags_end - name_end - 1)).split(',', Qt::SkipEmptyParts),
            line.sliced(tags_end + 1),
        });
    }
    s_loaded = icons;
    return icons;
}

LucideIcons::Icon const* LucideIcons::find(QStringView name) const
{
    auto it = std::find_if(m_icons.begin(), m_icons.end(), [&](auto const& icon) { return icon.name == name; });
    return it == m_icons.end() ? nullptr : &*it;
}

QStringList LucideIcons::search(QString const& query) const
{
    auto const wanted = query.simplified().toLower().replace(' ', '-');
    auto rank = [&](Icon const& icon) {
        if (icon.name == wanted)
            return 0;
        if (icon.name.startsWith(wanted))
            return 1;
        auto best = icon.name.contains("-" + wanted) ? 3 : 5;
        for (auto tag : icon.tags) {
            tag.replace(' ', '-');
            if (tag == wanted)
                return 2;
            if (tag.startsWith(wanted))
                best = std::min(best, 4);
        }
        return best;
    };

    QList<QStringList> names_by_rank(5);
    for (auto const& icon : m_icons) {
        if (auto found = rank(icon); found < names_by_rank.size())
            names_by_rank[found].append(icon.name);
    }
    QStringList names;
    for (auto const& ranked : names_by_rank)
        names += ranked;
    return names;
}

// NB: Qt's SVG image plugin draws the icon, so that the browser doesn't have to link with Qt SVG. Without the plugin,
// this returns a null pixmap.
static QPixmap lucide_pixmap(QStringView name, QColor const& color, int size, qreal device_pixel_ratio)
{
    auto pixel_size = qRound(size * device_pixel_ratio);
    auto key = QStringLiteral("lucide:%1:%2:%3").arg(name).arg(color.name()).arg(pixel_size);
    QPixmap pixmap;
    if (!QPixmapCache::find(key, &pixmap)) {
        auto const icons = LucideIcons::load();
        auto const* icon = icons->find(name);
        if (!icon)
            return {};
        auto ink = color.name().toLatin1();
        auto svg = R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">)"
            + icon->contents.toByteArray() + "</svg>";
        svg.replace("currentColor", ink);
        QBuffer buffer(&svg);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "svg");
        reader.setScaledSize({ pixel_size, pixel_size });
        pixmap = QPixmap::fromImage(reader.read());
        QPixmapCache::insert(key, pixmap);
    }
    pixmap.setDevicePixelRatio(device_pixel_ratio);
    return pixmap;
}

void paint_panel_icon(QPainter& painter, QRect const& rect, QString const& icon, QString const& panel_name, QColor const& color)
{
    auto is_from_set = icon.startsWith(LUCIDE_PREFIX);
    if (is_from_set) {
        auto pixmap = lucide_pixmap(QStringView(icon).sliced(LUCIDE_PREFIX.size()), color, PANEL_ICON_SIZE, painter.device()->devicePixelRatioF());
        if (!pixmap.isNull()) {
            painter.drawPixmap(rect.topLeft() + QPoint(rect.width() - PANEL_ICON_SIZE, rect.height() - PANEL_ICON_SIZE) / 2, pixmap);
            return;
        }
    }
    auto font = ChromeStyle::chrome_title_font();
    font.setBold(true);
    font.setPixelSize(PANEL_ICON_FONT_SIZE);
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(rect, Qt::AlignCenter, icon.isEmpty() || is_from_set ? panel_name.left(1).toUpper() : icon);
}

QIcon create_panel_icon(QString const& icon, QColor const& color, qreal device_pixel_ratio)
{
    if (!icon.startsWith(LUCIDE_PREFIX))
        return {};
    return lucide_pixmap(QStringView(icon).sliced(LUCIDE_PREFIX.size()), color, PANEL_MENU_ICON_SIZE, device_pixel_ratio);
}

}
