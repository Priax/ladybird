#include <UI/Qt/TabOutline.h>

#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <utility>

namespace Ladybird {

TabOutline::TabOutline()
{
    m_active_panel = add_panel(QStringLiteral("Tabs"));
}

TabOutline::Panel const* TabOutline::panel(int id) const
{
    auto it = std::find_if(m_panels.begin(), m_panels.end(), [id](auto const& panel) { return panel.id == id; });
    return it == m_panels.end() ? nullptr : &*it;
}

void TabOutline::set_active_panel(int id)
{
    if (panel(id))
        m_active_panel = id;
}

int TabOutline::add_panel(QString name, QString icon, QColor color)
{
    auto id = m_next_id++;
    m_panels.append({ id, std::move(name), std::move(icon), color });
    return id;
}

void TabOutline::update_panel(Panel const& changed)
{
    for (auto& panel : m_panels) {
        if (panel.id == changed.id)
            panel = changed;
    }
}

void TabOutline::move_panel(int id, int index)
{
    for (int i = 0; i < m_panels.size(); ++i) {
        if (m_panels[i].id == id) {
            m_panels.move(i, std::clamp(index, 0, static_cast<int>(m_panels.size()) - 1));
            return;
        }
    }
}

bool TabOutline::remove_panel(int id)
{
    if (m_panels.size() < 2)
        return false;
    for (int i = 0; i < m_panels.size(); ++i) {
        if (m_panels[i].id != id)
            continue;
        m_panels.removeAt(i);
        auto heir = m_panels[std::max(0, i - 1)].id;
        for (auto& entry : m_entries) {
            if (entry.panel == id)
                entry.panel = heir;
        }
        if (m_active_panel == id)
            m_active_panel = heir;
        return true;
    }
    return false;
}

TabOutline::Group const* TabOutline::group(int id) const
{
    auto it = m_groups.constFind(id);
    return it == m_groups.constEnd() ? nullptr : &*it;
}

QList<TabOutline::Group> TabOutline::groups_in_panel(int panel) const
{
    QSet<int> ids;
    for (auto const& entry : m_entries) {
        if (entry.panel == panel && entry.group)
            ids.insert(entry.group);
    }
    QList<Group> groups;
    for (auto id : ids)
        groups.append(m_groups.value(id));
    std::sort(groups.begin(), groups.end(), [](auto const& a, auto const& b) { return a.id < b.id; });
    return groups;
}

TabOutline::Key TabOutline::root_of(Key tab) const
{
    while (auto parent = parent_of(tab))
        tab = parent;
    return tab;
}

int TabOutline::group_of(Key tab) const
{
    return m_entries.value(root_of(tab)).group;
}

int TabOutline::create_group(QList<Key> const& tabs, QString name, QColor color)
{
    auto known = std::any_of(tabs.begin(), tabs.end(), [this](auto tab) { return m_entries.contains(tab); });
    if (!known)
        return 0;
    auto id = m_next_id++;
    m_groups.insert(id, { id, std::move(name), color, false });
    for (auto tab : tabs)
        add_to_group(tab, id);
    remove_empty_groups();
    return id;
}

void TabOutline::add_to_group(Key tab, int group)
{
    if (!m_entries.contains(tab) || !m_groups.contains(group))
        return;
    auto root = root_of(tab);
    m_entries[root].group = group;
    remove_empty_groups();
}

void TabOutline::leave_group(Key tab)
{
    if (!m_entries.contains(tab))
        return;
    m_entries[root_of(tab)].group = 0;
    remove_empty_groups();
}

void TabOutline::update_group(Group const& changed)
{
    if (m_groups.contains(changed.id))
        m_groups[changed.id] = changed;
}

void TabOutline::remove_group(int id)
{
    for (auto& entry : m_entries) {
        if (entry.group == id)
            entry.group = 0;
    }
    m_groups.remove(id);
}

void TabOutline::remove_empty_groups()
{
    QSet<int> used;
    for (auto const& entry : std::as_const(m_entries))
        used.insert(entry.group);
    m_groups.removeIf([&](auto const& it) { return !used.contains(it.key()); });
}

int TabOutline::panel_of(Key tab) const
{
    return m_entries.value(tab).panel;
}

TabOutline::Key TabOutline::parent_of(Key tab) const
{
    return m_entries.value(tab).parent;
}

int TabOutline::level_of(Key tab) const
{
    int level = 0;
    while ((tab = parent_of(tab)))
        ++level;
    return level;
}

bool TabOutline::is_folded(Key tab) const
{
    return m_entries.value(tab).folded;
}

void TabOutline::set_folded(Key tab, bool folded)
{
    if (auto it = m_entries.find(tab); it != m_entries.end())
        it->folded = folded;
}

bool TabOutline::is_descendant_of(Key tab, Key ancestor) const
{
    while ((tab = parent_of(tab))) {
        if (tab == ancestor)
            return true;
    }
    return false;
}

QList<TabOutline::Key> TabOutline::branch(Key tab, Order const& order) const
{
    QList<Key> tabs { tab };
    for (auto key : order) {
        if (is_descendant_of(key, tab))
            tabs.append(key);
    }
    return tabs;
}

void TabOutline::tab_opened(Key tab, Key opener, Order const& order)
{
    Entry entry { .panel = m_active_panel };
    if (m_entries.contains(opener) && opener != tab) {
        entry.panel = panel_of(opener);
        entry.parent = opener;
    } else {
        // A tab that opens in the middle of a branch or a group joins it, rather than splitting it.
        auto position = order.indexOf(tab);
        Key next = 0;
        for (auto i = position + 1; position >= 0 && i < order.size() && !next; ++i) {
            if (panel_of(order[i]) == entry.panel)
                next = order[i];
        }
        Key previous = 0;
        for (auto i = position - 1; i >= 0 && !previous; --i) {
            if (panel_of(order[i]) == entry.panel)
                previous = order[i];
        }
        if (next && parent_of(next))
            entry.parent = parent_of(next);
        else if (next && previous && group_of(next) && group_of(next) == group_of(previous))
            entry.group = group_of(next);
    }
    m_entries.insert(tab, entry);
}

void TabOutline::tab_closed(Key tab)
{
    auto closed = m_entries.take(tab);
    for (auto& entry : m_entries) {
        if (entry.parent != tab)
            continue;
        entry.parent = closed.parent;
        if (!closed.parent)
            entry.group = closed.group;
    }
    remove_empty_groups();
}

void TabOutline::remember_last_tab(Key tab)
{
    if (m_entries.contains(tab))
        m_last_tabs.insert(panel_of(tab), tab);
}

TabOutline::Key TabOutline::last_tab(int panel, Order const& order) const
{
    auto last = m_last_tabs.value(panel);
    Key first = 0;
    for (auto tab : order) {
        if (panel_of(tab) != panel)
            continue;
        if (tab == last)
            return tab;
        if (!first)
            first = tab;
    }
    return first;
}

void TabOutline::replace_tab(Key old_tab, Key new_tab)
{
    if (!m_entries.contains(old_tab) || old_tab == new_tab)
        return;
    for (auto& last : m_last_tabs) {
        if (last == old_tab)
            last = new_tab;
    }
    m_entries.insert(new_tab, m_entries.take(old_tab));
    for (auto& entry : m_entries) {
        if (entry.parent == old_tab)
            entry.parent = new_tab;
    }
}

void TabOutline::move_to_panel(Key tab, int panel, Order const& order)
{
    if (!m_entries.contains(tab) || !this->panel(panel))
        return;
    for (auto key : branch(tab, order))
        m_entries[key].panel = panel;
    m_entries[tab].parent = 0;
    m_entries[tab].group = 0;
    remove_empty_groups();
}

void TabOutline::move_group_to_panel(int group, int panel)
{
    if (!m_groups.contains(group) || !this->panel(panel))
        return;
    QList<Key> tabs;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
        if (group_of(it.key()) == group)
            tabs.append(it.key());
    }
    for (auto tab : tabs)
        m_entries[tab].panel = panel;
}

QList<TabOutline::Key> TabOutline::branches(QList<Key> const& tabs, Order const& order) const
{
    QSet<Key> const roots(tabs.begin(), tabs.end());
    QList<Key> found;
    for (auto tab : order) {
        auto ancestor = tab;
        while (ancestor && !roots.contains(ancestor))
            ancestor = parent_of(ancestor);
        if (ancestor)
            found.append(tab);
    }
    return found;
}

QSet<int> TabOutline::whole_groups(QList<Key> const& tabs) const
{
    QSet<Key> const moving(tabs.begin(), tabs.end());
    QSet<int> whole;
    QSet<int> split;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
        if (auto group = group_of(it.key()))
            (moving.contains(it.key()) ? whole : split).insert(group);
    }
    return whole - split;
}

void TabOutline::move_tabs(QList<Key> const& tabs, int panel, Key parent, int group)
{
    QSet<Key> const moving(tabs.begin(), tabs.end());
    if (!this->panel(panel) || moving.contains(parent))
        return;
    auto const whole = parent || group ? QSet<int> {} : whole_groups(tabs);
    for (auto tab : tabs) {
        auto it = m_entries.find(tab);
        if (it == m_entries.end())
            continue;
        it->panel = panel;
        if (moving.contains(it->parent))
            continue;
        // NB: Only the root of a branch holds its group.
        auto own_group = it->parent ? 0 : it->group;
        it->parent = parent;
        it->group = group && !parent ? group : (whole.contains(own_group) ? own_group : 0);
    }
    remove_empty_groups();
}

int TabOutline::position_for(Place const& place, Order const& order, int wanted) const
{
    auto fits_between = [&](Key previous, Key next) {
        if (place.parent) {
            return (previous == place.parent || is_descendant_of(previous, place.parent))
                && (!next || parent_of(next) == place.parent || !is_descendant_of(next, place.parent));
        }
        if (next && parent_of(next))
            return false;
        auto group_above = previous ? group_of(previous) : 0;
        auto group_below = next ? group_of(next) : 0;
        if (place.group && place.group->id)
            return group_above == place.group->id || group_below == place.group->id;
        return !group_above || group_above != group_below;
    };

    std::optional<int> best;
    Key previous = 0;
    int lowest = 0;
    for (int position = 0; position <= order.size(); ++position) {
        auto is_end = position == order.size();
        if (!is_end && panel_of(order[position]) != place.panel)
            continue;
        if (fits_between(previous, is_end ? 0 : order[position])) {
            auto candidate = std::clamp(wanted, lowest, position);
            if (!best || std::abs(candidate - wanted) < std::abs(*best - wanted))
                best = candidate;
        }
        if (!is_end) {
            previous = order[position];
            lowest = position + 1;
        }
    }
    return best.value_or(static_cast<int>(order.size()));
}

void TabOutline::tab_put_back(Key tab, Place const& place)
{
    Entry entry { .panel = place.panel, .parent = place.parent };
    if (!place.parent && place.group) {
        auto group = *place.group;
        if (!group.id) {
            group.id = m_next_id++;
            m_groups.insert(group.id, group);
        }
        entry.group = group.id;
    }
    m_entries.insert(tab, entry);
}

void TabOutline::set_parent(Key tab, Key parent)
{
    if (!m_entries.contains(tab) || tab == parent || (parent && (!m_entries.contains(parent) || is_descendant_of(parent, tab))))
        return;
    m_entries[tab].parent = parent;
    if (parent)
        m_entries[tab].group = 0;
    remove_empty_groups();
}

void TabOutline::normalize(Order const& order)
{
    QSet<Key> known(order.begin(), order.end());
    m_entries.removeIf([&](auto const& it) { return !known.contains(it.key()); });

    struct PanelState {
        QList<Key> ancestors;
        QSet<int> finished_groups;
        int group { 0 };
    };
    QHash<int, PanelState> states;
    for (auto tab : order) {
        if (!m_entries.contains(tab))
            m_entries.insert(tab, { .panel = m_active_panel });
        auto& entry = m_entries[tab];
        if (!panel(entry.panel))
            entry.panel = m_active_panel;
        auto& state = states[entry.panel];

        if (entry.parent) {
            auto depth = state.ancestors.indexOf(entry.parent);
            if (depth < 0)
                entry.parent = 0;
            else
                state.ancestors.resize(depth + 1);
        }
        if (!entry.parent) {
            state.ancestors.clear();
            if (entry.group && (!m_groups.contains(entry.group) || state.finished_groups.contains(entry.group)))
                entry.group = 0;
            if (state.group && state.group != entry.group)
                state.finished_groups.insert(state.group);
            state.group = entry.group;
        } else {
            entry.group = 0;
        }
        state.ancestors.append(tab);
    }
    remove_empty_groups();
}

void TabOutline::reveal(Key tab)
{
    if (!m_entries.contains(tab))
        return;
    m_active_panel = panel_of(tab);
    if (auto it = m_groups.find(group_of(tab)); it != m_groups.end())
        it->folded = false;
    for (auto parent = parent_of(tab); parent; parent = parent_of(parent))
        m_entries[parent].folded = false;
}

QList<TabOutline::Row> TabOutline::rows(Order const& order, Key current) const
{
    QSet<Key> parents;
    for (auto const& entry : m_entries) {
        if (entry.parent)
            parents.insert(entry.parent);
    }

    QList<Row> rows;
    int shown_group = 0;
    for (int position = 0; position < order.size(); ++position) {
        auto tab = order[position];
        auto const entry = m_entries.value(tab);
        if (entry.panel != m_active_panel)
            continue;

        auto const* group = this->group(group_of(tab));
        if (group && group->id != shown_group)
            rows.append({ Row::Kind::Group, position, group->id, 0, true, group->folded });
        shown_group = group ? group->id : 0;

        // The current tab stays in view in a folded branch or group.
        auto hidden = group && group->folded;
        int level = group ? 1 : 0;
        for (auto parent = entry.parent; parent; parent = parent_of(parent)) {
            hidden = hidden || is_folded(parent);
            ++level;
        }
        if (hidden && tab != current)
            continue;
        rows.append({ Row::Kind::Tab, position, shown_group, level, parents.contains(tab), entry.folded });
    }
    return rows;
}

int TabOutline::tab_count(int panel, Order const& order) const
{
    return static_cast<int>(std::count_if(order.begin(), order.end(), [&](auto tab) { return panel_of(tab) == panel; }));
}

static QJsonValue color_to_json(QColor const& color)
{
    return color.isValid() ? QJsonValue { color.name() } : QJsonValue {};
}

QJsonObject TabOutline::to_json(Order const& order, std::function<qint64(Key)> const& id_of) const
{
    QJsonArray panels;
    for (auto const& panel : m_panels) {
        QJsonObject json { { "id", panel.id }, { "name", panel.name }, { "icon", panel.icon }, { "color", color_to_json(panel.color) } };
        if (auto last = last_tab(panel.id, order))
            json["lastTab"] = QString::number(id_of(last));
        panels.append(json);
    }
    QJsonArray groups;
    for (auto const& group : m_groups)
        groups.append(QJsonObject { { "id", group.id }, { "name", group.name }, { "color", color_to_json(group.color) }, { "folded", group.folded } });
    QJsonArray tabs;
    for (auto tab : order) {
        auto id = id_of(tab);
        if (!id || !m_entries.contains(tab))
            continue;
        auto const entry = m_entries.value(tab);
        tabs.append(QJsonObject {
            { "id", QString::number(id) },
            { "panel", entry.panel },
            { "group", entry.group },
            { "parent", QString::number(entry.parent ? id_of(entry.parent) : 0) },
            { "folded", entry.folded },
        });
    }
    return { { "active", m_active_panel }, { "nextId", m_next_id }, { "panels", panels }, { "groups", groups }, { "tabs", tabs } };
}

QJsonObject TabOutline::leaving_tabs_to_json(QList<Key> const& tabs, std::function<qint64(Key)> const& id_of) const
{
    auto leaving = *this;
    for (auto const& panel : m_panels) {
        QList<Key> tabs_of_panel;
        for (auto tab : tabs) {
            if (panel_of(tab) == panel.id)
                tabs_of_panel.append(tab);
        }
        leaving.move_tabs(tabs_of_panel, panel.id, 0, 0);
    }
    return leaving.to_json(tabs, id_of);
}

QJsonObject TabOutline::place_to_json(Key tab, std::function<qint64(Key)> const& id_of) const
{
    auto const* panel = this->panel(panel_of(tab));
    if (!panel)
        return {};
    auto parent = parent_of(tab);
    QJsonObject json {
        { "panel", panel->id },
        { "panelName", panel->name },
        { "parent", QString::number(parent ? id_of(parent) : 0) },
    };
    if (auto const* group = this->group(group_of(tab)))
        json["group"] = QJsonObject { { "id", group->id }, { "name", group->name }, { "color", color_to_json(group->color) } };
    return json;
}

TabOutline::Place TabOutline::place_from_json(QJsonObject const& json, bool same_window, Order const& order, std::function<qint64(Key)> const& id_of) const
{
    Place place;
    if (auto id = json["panel"].toInt(); same_window && panel(id))
        place.panel = id;
    for (auto const& panel : m_panels) {
        if (!place.panel && panel.name == json["panelName"].toString())
            place.panel = panel.id;
    }
    if (!place.panel) {
        place.panel = m_active_panel;
        return place;
    }

    if (auto parent_id = json["parent"].toString().toLongLong()) {
        for (auto tab : order) {
            if (panel_of(tab) == place.panel && id_of(tab) == parent_id)
                place.parent = tab;
        }
    }
    auto const saved_group = json["group"].toObject();
    if (place.parent || saved_group.isEmpty())
        return place;

    place.group = Group { 0, saved_group["name"].toString(), QColor(saved_group["color"].toString()), false };
    for (auto const& group : groups_in_panel(place.panel)) {
        if (same_window && group.id == saved_group["id"].toInt()) {
            place.group = group;
            break;
        }
        if (!place.group->id && group.name == place.group->name)
            place.group = group;
    }
    return place;
}

void TabOutline::restore(QJsonObject const& json, Order const& order, std::function<qint64(Key)> const& id_of)
{
    QList<Panel> panels;
    int highest_id = 0;
    for (auto const value : json["panels"].toArray()) {
        auto const object = value.toObject();
        Panel panel { object["id"].toInt(), object["name"].toString(), object["icon"].toString(), QColor(object["color"].toString()) };
        auto is_duplicate = std::any_of(panels.begin(), panels.end(), [&](auto const& other) { return other.id == panel.id; });
        if (panel.id <= 0 || is_duplicate)
            continue;
        highest_id = std::max(highest_id, panel.id);
        panels.append(panel);
    }
    if (panels.isEmpty())
        return;

    m_panels = panels;
    m_groups.clear();
    m_entries.clear();
    for (auto const value : json["groups"].toArray()) {
        auto const object = value.toObject();
        Group group { object["id"].toInt(), object["name"].toString(), QColor(object["color"].toString()), object["folded"].toBool() };
        if (group.id <= 0)
            continue;
        highest_id = std::max(highest_id, group.id);
        m_groups.insert(group.id, group);
    }
    m_next_id = std::max(highest_id + 1, json["nextId"].toInt());
    m_active_panel = m_panels.first().id;
    set_active_panel(json["active"].toInt());

    QHash<qint64, Key> tabs_by_id;
    for (auto tab : order) {
        if (auto id = id_of(tab))
            tabs_by_id.insert(id, tab);
    }
    for (auto const value : json["tabs"].toArray()) {
        auto const object = value.toObject();
        auto tab = tabs_by_id.value(object["id"].toString().toLongLong());
        if (!tab)
            continue;
        auto parent = tabs_by_id.value(object["parent"].toString().toLongLong());
        m_entries.insert(tab, { object["panel"].toInt(), object["group"].toInt(), parent == tab ? 0 : parent, object["folded"].toBool() });
    }
    break_cycles();
    normalize(order);

    m_last_tabs.clear();
    for (auto const value : json["panels"].toArray()) {
        auto const object = value.toObject();
        if (auto tab = tabs_by_id.value(object["lastTab"].toString().toLongLong()))
            m_last_tabs.insert(object["id"].toInt(), tab);
    }
}

void TabOutline::adopt(QJsonObject const& json, QList<Key> const& tabs, Order const& order, std::function<qint64(Key)> const& id_of)
{
    QHash<qint64, Key> tabs_by_id;
    for (auto tab : tabs) {
        if (auto id = id_of(tab))
            tabs_by_id.insert(id, tab);
    }

    // NB: Two windows can give the same ID to different panels, so the name decides.
    QHash<int, int> panel_ids;
    auto panel_for = [&](int saved_id) {
        if (auto it = panel_ids.constFind(saved_id); it != panel_ids.constEnd())
            return *it;
        int id = 0;
        for (auto const value : json["panels"].toArray()) {
            auto const object = value.toObject();
            if (object["id"].toInt() != saved_id)
                continue;
            auto const name = object["name"].toString();
            for (auto const& panel : m_panels) {
                if (panel.name == name && (!id || panel.id == saved_id))
                    id = panel.id;
            }
            if (!id)
                id = add_panel(name, object["icon"].toString(), QColor(object["color"].toString()));
            break;
        }
        panel_ids.insert(saved_id, id);
        return id;
    };

    QHash<int, int> group_ids;
    for (auto const value : json["groups"].toArray()) {
        auto const object = value.toObject();
        Group group { m_next_id++, object["name"].toString(), QColor(object["color"].toString()), object["folded"].toBool() };
        group_ids.insert(object["id"].toInt(), group.id);
        m_groups.insert(group.id, group);
    }

    for (auto const value : json["tabs"].toArray()) {
        auto const object = value.toObject();
        auto tab = tabs_by_id.value(object["id"].toString().toLongLong());
        auto panel = tab ? panel_for(object["panel"].toInt()) : 0;
        if (!panel)
            continue;
        auto parent = tabs_by_id.value(object["parent"].toString().toLongLong());
        m_entries.insert(tab, { panel, group_ids.value(object["group"].toInt()), parent == tab ? 0 : parent, object["folded"].toBool() });
    }
    break_cycles();
    normalize(order);
}

void TabOutline::break_cycles()
{
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
        QSet<Key> seen { it.key() };
        for (auto parent = it->parent; parent; parent = parent_of(parent)) {
            if (seen.contains(parent)) {
                it->parent = 0;
                break;
            }
            seen.insert(parent);
        }
    }
}

}
