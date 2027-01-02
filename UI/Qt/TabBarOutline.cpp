#include <AK/StdLibExtras.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/Menu.h>
#include <UI/Qt/TabBar.h>
#include <UI/Qt/TabPanels.h>

#include <QAccessible>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QTimer>

namespace Ladybird {

// How far the pointer moves sideways to nest a dragged tab one level deeper.
static constexpr int OUTLINE_DRAG_LEVEL_DISTANCE = 18;

bool TabBar::takes_keyboard_focus() const
{
    return tab_layout() != TabLayout::Horizontal && isVisible() && m_tab_widget && !shown_items().isEmpty();
}

void TabBar::focus_first_item()
{
    m_focused_item = shown_items().value(0);
    setFocus(Qt::OtherFocusReason);
}

// NB: Tab goes back and forth between the panels and the tabs.
bool TabBar::focusNextPrevChild(bool next)
{
    if (next || !takes_keyboard_focus())
        return QTabBar::focusNextPrevChild(next);
    m_tab_widget->panel_strip()->setFocus(Qt::BacktabFocusReason);
    return true;
}

void TabBar::focusInEvent(QFocusEvent* event)
{
    QTabBar::focusInEvent(event);
    // NB: The focus also comes back here from a menu or a dialog, and then stays on the item it was on.
    if (event->reason() == Qt::ShortcutFocusReason)
        m_focused_item = 0;
    if (takes_keyboard_focus())
        focus_item(focused_painted_item());
}

void TabBar::focusOutEvent(QFocusEvent* event)
{
    QTabBar::focusOutEvent(event);
    update();
}

void TabBar::keyPressEvent(QKeyEvent* event)
{
    if (!takes_keyboard_focus())
        QTabBar::keyPressEvent(event);
    else if (press_key_on_item(*event))
        event->accept();
    else
        event->ignore();
}

bool TabBar::press_key_on_item(QKeyEvent const& event)
{
    auto const items = shown_items();
    auto item = focused_painted_item();
    auto position = items.indexOf(item);
    if (position < 0)
        return false;
    auto* tab = tab_of_item(item);
    auto row = row_of_item(item);
    auto can_fold = row >= 0 && (!tab || m_outline_rows[row].has_children);
    auto is_folded = can_fold && m_outline_rows[row].folded;
    auto* browser_window = qobject_cast<BrowserWindow*>(window());

    auto move_to = [&](qsizetype target) {
        auto next = items[clamp<qsizetype>(target, 0, items.size() - 1)];
        if (auto* next_tab = tab_of_item(next); next_tab && !next_tab->is_pinned() && event.modifiers().testFlag(Qt::ShiftModifier))
            select_tabs_up_to(*next_tab, false);
        focus_item(next);
    };

    switch (event.key()) {
    case Qt::Key_Up:
        if (position == 0 && !event.modifiers().testFlag(Qt::ShiftModifier))
            m_tab_widget->panel_strip()->setFocus(Qt::OtherFocusReason);
        else
            move_to(position - 1);
        return true;
    case Qt::Key_Down:
        move_to(position + 1);
        return true;
    case Qt::Key_Home:
        move_to(0);
        return true;
    case Qt::Key_End:
        move_to(items.size() - 1);
        return true;
    case Qt::Key_Right:
        if (is_folded)
            set_row_folded(row, false);
        else if (can_fold)
            move_to(position + 1);
        return true;
    case Qt::Key_Left:
        if (can_fold && !is_folded)
            set_row_folded(row, true);
        else if (auto parent = tab ? m_outline.parent_of(outline_key(tab)) : 0)
            focus_item(static_cast<PaintedItems::Id>(parent));
        else if (auto group = tab ? m_outline.group_of(outline_key(tab)) : 0)
            focus_item(-static_cast<PaintedItems::Id>(group));
        return true;
    case Qt::Key_Space:
        if (tab && !tab->is_pinned() && event.modifiers().testFlag(Qt::ControlModifier)) {
            toggle_selected_tab(*tab);
            update();
        } else {
            act_on_painted_item(item, PaintedItems::Action::Press);
        }
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        // Selecting another tab gives the focus to its page, or to the address field if the page is blank.
        if (auto index = tab ? m_tab_widget->index_of(tab) : -1; tab && index != currentIndex())
            setCurrentIndex(index);
        else if (!tab)
            act_on_painted_item(item, PaintedItems::Action::Press);
        else if (browser_window)
            browser_window->focus_page();
        return true;
    case Qt::Key_F2:
        if (!tab)
            rename_group(*this, static_cast<int>(-item));
        return true;
    case Qt::Key_Escape:
        if (!m_selected_tabs.isEmpty())
            clear_selected_tabs();
        else if (browser_window)
            browser_window->focus_page();
        return true;
    default:
        return false;
    }
}

void TabBar::set_row_folded(int row, bool folded)
{
    auto const entry = m_outline_rows[row];
    if (entry.folded == folded)
        return;
    if (entry.kind == TabOutline::Row::Kind::Group) {
        toggle_group(entry.group);
        return;
    }
    auto key = outline_order()[entry.position];
    m_outline.set_folded(key, folded);
    outline_changed();
    painted_item_fold_changed(*this, static_cast<PaintedItems::Id>(key));
}

QList<TabOutline::Key> TabBar::tabs_to_group() const
{
    if (tab_layout() == TabLayout::Horizontal)
        return {};
    auto tabs = selected_tabs();
    if (auto* current = m_tab_widget ? m_tab_widget->tab(currentIndex()) : nullptr; tabs.isEmpty() && current && !current->is_pinned())
        tabs.append(outline_key(current));
    return tabs;
}

void TabBar::group_selected_tabs()
{
    if (auto tabs = tabs_to_group(); !tabs.isEmpty())
        ask_for_group(*this, tabs);
}

QString TabBar::painted_items_name() const
{
    return "Tabs";
}

QList<PaintedItems::Id> TabBar::shown_items() const
{
    QList<PaintedItems::Id> items;
    auto fixed_count = tab_layout() == TabLayout::Horizontal ? count() : pinned_tab_count();
    for (int index = 0; index < fixed_count; ++index)
        items.append(static_cast<PaintedItems::Id>(outline_key(m_tab_widget->tab(index))));
    if (tab_layout() == TabLayout::Horizontal)
        return items;
    auto const order = outline_order();
    for (auto const& row : m_outline_rows)
        items.append(row.kind == TabOutline::Row::Kind::Group ? -static_cast<PaintedItems::Id>(row.group) : static_cast<PaintedItems::Id>(order.value(row.position)));
    return items;
}

// NB: QTabBar reports the tab it selects by its index, so all of the tabs come first, even those that have no row.
QList<PaintedItems::Id> TabBar::painted_items() const
{
    QList<PaintedItems::Id> items;
    if (!m_tab_widget)
        return items;
    for (int index = 0; index < count(); ++index)
        items.append(static_cast<PaintedItems::Id>(outline_key(m_tab_widget->tab(index))));
    if (tab_layout() == TabLayout::Horizontal)
        return items;
    for (auto const& row : m_outline_rows) {
        if (row.kind == TabOutline::Row::Kind::Group)
            items.append(-static_cast<PaintedItems::Id>(row.group));
    }
    return items;
}

Tab* TabBar::tab_of_item(PaintedItems::Id item) const
{
    for (int index = 0; m_tab_widget && item > 0 && index < count(); ++index) {
        if (auto* tab = m_tab_widget->tab(index); static_cast<PaintedItems::Id>(outline_key(tab)) == item)
            return tab;
    }
    return nullptr;
}

int TabBar::row_of_item(PaintedItems::Id item) const
{
    if (tab_layout() == TabLayout::Horizontal)
        return -1;
    return item > 0 ? m_outline_row_by_tab.value(static_cast<TabOutline::Key>(item), -1) : outline_row_of_group(static_cast<int>(-item));
}

QRect TabBar::item_rect(PaintedItems::Id item) const
{
    if (auto* tab = tab_of_item(item))
        return visual_tab_rect(m_tab_widget->index_of(tab));
    auto row = item < 0 ? row_of_item(item) : -1;
    return row < 0 ? QRect {} : outline_row_rect(row, pinned_region());
}

std::optional<PaintedItems::Item> TabBar::painted_item(PaintedItems::Id id) const
{
    auto* tab = tab_of_item(id);
    auto const* group = id < 0 ? m_outline.group(static_cast<int>(-id)) : nullptr;
    if (!tab && !group)
        return {};

    PaintedItems::Item item;
    item.rect = item_rect(id);
    item.has_menu = true;
    auto const shown = shown_items();
    if (auto position = shown.indexOf(id); position >= 0) {
        item.position = static_cast<int>(position) + 1;
        item.item_count = static_cast<int>(shown.size());
    }
    auto row = row_of_item(id);
    if (row >= 0 && (group || m_outline_rows[row].has_children)) {
        item.state.expandable = true;
        item.state.expanded = !m_outline_rows[row].folded;
        item.state.collapsed = m_outline_rows[row].folded;
    }

    if (group) {
        auto tab_count = tabs_in_group(group->id).size();
        auto color = outline_color_name(group->color);
        item.name = QStringLiteral("%1, %2, %3").arg(group->name, color.isEmpty() ? QStringLiteral("group") : QStringLiteral("%1 group").arg(color.toLower()), tab_count == 1 ? QStringLiteral("1 tab") : QStringLiteral("%1 tabs").arg(tab_count));
        item.level = 1;
        return item;
    }

    auto key = outline_key(tab);
    item.role = QAccessible::PageTab;
    item.name = tab->title();
    item.state.selectable = true;
    item.state.selected = m_tab_widget->index_of(tab) == currentIndex() || m_selected_tabs.contains(key);
    if (tab->is_pinned()) {
        item.description = "Pinned";
        return item;
    }
    if (tab_layout() == TabLayout::Horizontal)
        return item;
    if (row >= 0)
        item.level = m_outline_rows[row].level + 1;
    if (auto* parent = tab_of_item(static_cast<PaintedItems::Id>(m_outline.parent_of(key))))
        item.description = QStringLiteral("Under %1").arg(parent->title());
    else if (auto const* own_group = m_outline.group(m_outline.group_of(key)))
        item.description = QStringLiteral("In group %1").arg(own_group->name);
    return item;
}

PaintedItems::Id TabBar::focused_painted_item() const
{
    if (!hasFocus() || !m_tab_widget)
        return 0;
    auto const items = shown_items();
    if (items.contains(m_focused_item))
        return m_focused_item;
    auto current = static_cast<PaintedItems::Id>(outline_key(m_tab_widget->tab(currentIndex())));
    return items.contains(current) ? current : items.value(0);
}

void TabBar::act_on_painted_item(PaintedItems::Id item, PaintedItems::Action action)
{
    if (action == PaintedItems::Action::ShowMenu)
        show_item_menu(item, mapToGlobal(item_rect(item).center()));
    else if (auto* tab = tab_of_item(item))
        m_tab_widget->keep_focus_during([&] { setCurrentIndex(m_tab_widget->index_of(tab)); });
    else
        toggle_group(static_cast<int>(-item));
}

void TabBar::focus_item(PaintedItems::Id item)
{
    if (!item)
        return;
    m_focused_item = item;
    if (auto* tab = tab_of_item(item))
        ensure_tab_visible(m_tab_widget->index_of(tab));
    else if (auto row = row_of_item(item); row >= 0)
        ensure_row_visible(row);
    update();
    m_announced_focus = item;
    painted_item_focused(*this, item);
}

void TabBar::show_item_menu(PaintedItems::Id item, QPoint global_position)
{
    auto* tab = tab_of_item(item);
    if (!tab) {
        show_group_menu(*this, static_cast<int>(-item), global_position);
        return;
    }
    m_pressed_tab = nullptr;
    if (m_selected_tabs.size() > 1 && m_selected_tabs.contains(outline_key(tab))) {
        show_selected_tabs_menu(*this, global_position);
        return;
    }
    clear_selected_tabs();
    execute_sidebar_menu(*tab->context_menu(), global_position);
}

// NB: A menu deleted as soon as it closes takes along the record Qt keeps of the widget last under the pointer. If a
//     dialog opened from it, the sidebar is then not told that the pointer enters it, and doesn't open.
QMenu& TabBar::create_sidebar_menu()
{
    return replace_context_menu(m_created_sidebar_menu, *new QMenu(this));
}

void TabBar::execute_sidebar_menu(QMenu& menu, QPoint global_position)
{
    if (m_tab_widget)
        m_tab_widget->execute_sidebar_menu(menu, global_position);
}

QRect TabBar::drag_source_rect(int index) const
{
    if (auto row = m_dragged_group ? outline_row_of_group(m_dragged_group) : -1; row >= 0)
        return outline_row_rect(row, pinned_region());
    return visual_tab_rect(index);
}

// A tab dragged along the outline shows as its icon, and a group as its initial, which leaves the rows and panels under
// the pointer in view.
bool TabBar::drags_icon_only(int index) const
{
    return tab_layout() != TabLayout::Horizontal && (m_dragged_group || index >= pinned_tab_count());
}

void TabBar::start_group_drag()
{
    for (auto key : outline_order()) {
        if (m_outline.group_of(key) != m_pressed_group)
            continue;
        m_dragged_group = exchange(m_pressed_group, 0);
        start_strip_drag(m_tab_widget->index_of(reinterpret_cast<Tab*>(key)));
        return;
    }
    m_pressed_group = 0;
}

// NB: Only movement that is mostly sideways picks the level. The pointer also drifts sideways on its way to a row.
void TabBar::track_outline_drop(QPoint position)
{
    auto movement = position - exchange(m_strip_drag_position, position);
    if (!drags_along_outline())
        return;
    if (auto slot = outline_slot_at(position); slot != m_tracked_slot) {
        // NB: The first move also starts the drag, and counts.
        if (m_tracked_slot >= 0)
            movement = {};
        m_tracked_slot = slot;
        m_drag_sideways = 0;
    }
    if (abs(movement.x()) > abs(movement.y()))
        m_drag_sideways += movement.x();

    auto drop = outline_drop_at(position);
    if (!drop.has_value())
        return;
    // Going back takes effect at once, however far the pointer went past the last level that fits.
    auto reached = (drop->level - drop->default_level) * OUTLINE_DRAG_LEVEL_DISTANCE;
    m_drag_sideways = clamp(m_drag_sideways, reached - (OUTLINE_DRAG_LEVEL_DISTANCE / 2), reached + (OUTLINE_DRAG_LEVEL_DISTANCE / 2));
    if (m_tracked_level != drop->level) {
        m_tracked_level = drop->level;
        update();
    }
}

void TabBar::switch_to_panel(int panel, SelectLastTab select)
{
    m_outline.set_active_panel(panel);
    outline_changed();
    if (auto const* shown = m_outline.panel(panel)) {
        auto tab_count = m_outline.tab_count(panel, outline_order());
        announce(*this, tab_count == 1 ? QStringLiteral("Panel %1, 1 tab").arg(shown->name) : QStringLiteral("Panel %1, %2 tabs").arg(shown->name).arg(tab_count));
    }
    if (select == SelectLastTab::AtOnce)
        select_last_tab();
    else
        m_select_last_tab_timer->start();
}

bool TabBar::can_step_panels() const
{
    return tab_layout() != TabLayout::Horizontal && m_outline.panels().size() > 1;
}

void TabBar::step_panel(int step, StepsAround steps_around)
{
    if (!can_step_panels())
        return;
    auto const& panels = m_outline.panels();
    auto count = static_cast<int>(panels.size());
    int index = 0;
    while (index < count && panels[index].id != m_outline.active_panel())
        ++index;
    index += step;
    if (steps_around == StepsAround::Yes)
        index = (index + count) % count;
    if (index >= 0 && index < count && panels[index].id != m_outline.active_panel())
        switch_to_panel(panels[index].id, SelectLastTab::AfterDelay);
}

TabOutline::Order TabBar::outline_order() const
{
    TabOutline::Order order;
    if (!m_tab_widget)
        return order;
    for (int index = pinned_tab_count(); index < count(); ++index) {
        if (auto* tab = m_tab_widget->tab(index))
            order.append(outline_key(tab));
    }
    return order;
}

void TabBar::update_outline_rows()
{
    if (!m_tab_widget || m_outline_is_moving_tabs)
        return;

    auto order = outline_order();
    m_outline.normalize(order);
    auto current = outline_key(m_tab_widget->tab(currentIndex()));
    m_outline.remember_last_tab(current);
    m_outline_rows = m_outline.rows(order, current);
    // NB: Dragging the selected tabs can open other panels on the way.
    if (!m_strip_drag_card)
        m_selected_tabs.removeIf([&](auto tab) { return m_outline.panel_of(tab) != m_outline.active_panel(); });
    m_outline_row_by_tab.clear();
    for (int row = 0; row < m_outline_rows.size(); ++row) {
        if (m_outline_rows[row].kind == TabOutline::Row::Kind::Tab)
            m_outline_row_by_tab.insert(order[m_outline_rows[row].position], row);
    }
}

void TabBar::outline_changed()
{
    if (m_outline_is_moving_tabs)
        return;

    update_outline_rows();
    if (m_tab_widget && m_tab_widget->tab_updates_deferred())
        return;
    updateGeometry();
    set_scroll_offset(m_scroll_offset);
    update_tab_button_geometry();
    update();
    emit outline_updated();
    // An empty panel has nothing to focus.
    if (hasFocus() && tab_layout() != TabLayout::Horizontal && m_tab_widget && shown_items().isEmpty())
        m_tab_widget->panel_strip()->setFocus(Qt::OtherFocusReason);
    if (QAccessible::isActive()) {
        if (auto items = painted_items(); items != m_announced_items) {
            m_announced_items = items;
            painted_items_changed(*this);
        }
        // Another item takes the focus when the one that had it is no longer in view.
        if (auto item = focused_painted_item(); item != m_announced_focus) {
            m_announced_focus = item;
            painted_item_focused(*this, item);
        }
    }
}

int TabBar::index_after_branch(Tab const& tab) const
{
    auto order = outline_order();
    auto last = m_outline.branch(outline_key(&tab), order).last();
    auto position = order.indexOf(last);
    return position < 0 ? pinned_tab_count() : pinned_tab_count() + static_cast<int>(position) + 1;
}

int TabBar::outline_row_of(int index) const
{
    auto* tab = m_tab_widget ? m_tab_widget->tab(index) : nullptr;
    return tab ? m_outline_row_by_tab.value(outline_key(tab), -1) : -1;
}

int TabBar::outline_row_of_group(int group) const
{
    for (int row = 0; row < m_outline_rows.size(); ++row) {
        if (m_outline_rows[row].kind == TabOutline::Row::Kind::Group && m_outline_rows[row].group == group)
            return row;
    }
    return -1;
}

// Moves the tabs next to each other, in the given order.
void TabBar::move_tabs_before(QList<TabOutline::Key> const& tabs, TabOutline::Key before)
{
    TabOutline::Order order;
    for (auto key : outline_order()) {
        if (!tabs.contains(key))
            order.append(key);
    }
    auto position = before ? order.indexOf(before) : -1;
    if (position < 0)
        position = order.size();

    // NB: The outline is only right again once the last tab is in place.
    m_outline_is_moving_tabs = true;
    auto first = pinned_tab_count() + static_cast<int>(position);
    auto last = first + static_cast<int>(tabs.size()) - 1;
    for (int i = 0; i < tabs.size(); ++i) {
        auto from = m_tab_widget->index_of(reinterpret_cast<Tab*>(tabs[i]));
        auto to = from < first ? last : first + i;
        if (from >= 0 && from != to)
            moveTab(from, to);
    }
    m_outline_is_moving_tabs = false;
}

// NB: The tabs of the other panels can sit between those of the branch, and would split it in the new panel.
void TabBar::move_to_panel(QList<TabOutline::Key> const& selected, int panel)
{
    auto const tabs = m_outline.branches(selected, outline_order());
    move_tabs_before(tabs, 0);
    if (selected.size() == 1)
        m_outline.move_to_panel(selected.first(), panel, outline_order());
    else
        m_outline.move_tabs(tabs, panel, 0, 0);
    outline_changed();
}

void TabBar::move_group_to_panel(int group, int panel)
{
    move_tabs_before(tabs_in_group(group), 0);
    m_outline.move_group_to_panel(group, panel);
    outline_changed();
}

int TabBar::prepare_to_put_back(TabOutline::Place place, int wanted_index)
{
    auto position = m_outline.position_for(place, outline_order(), wanted_index - pinned_tab_count());
    m_place_of_inserted_tab = AK::move(place);
    return pinned_tab_count() + position;
}

void TabBar::create_group_with(QList<TabOutline::Key> const& selected, QString const& name, QColor color)
{
    auto const order = outline_order();
    auto const tabs = m_outline.branches(selected, order);
    if (tabs.isEmpty())
        return;
    auto panel = m_outline.panel_of(tabs.first());
    if (selected.size() == 1) {
        // NB: A tab from inside a tree or a group moves below it, so as not to split it.
        if (m_outline.parent_of(tabs.first()) || m_outline.group_of(tabs.first()))
            move_tab_to_group(tabs.first(), 0);
    } else {
        // The tabs gather where the first of them is, or beside the tree or the group it is in.
        TabOutline::Order others;
        int position = 0;
        for (auto key : order) {
            if (key == tabs.first())
                position = static_cast<int>(others.size());
            if (!tabs.contains(key))
                others.append(key);
        }
        move_tabs_before(tabs, others.value(m_outline.position_for({ .panel = panel, .parent = 0, .group = {} }, others, position)));
        m_outline.move_tabs(tabs, panel, 0, 0);
    }
    m_outline.create_group(tabs, name, color);
    clear_selected_tabs();
    outline_changed();
}

void TabBar::move_to_group(QList<TabOutline::Key> const& selected, int group)
{
    auto const tabs = m_outline.branches(selected, outline_order());
    // NB: Out of a group, each branch lands right below it, so the last one goes first.
    for (qsizetype i = 0; i < tabs.size(); ++i) {
        auto tab = tabs[group ? i : tabs.size() - 1 - i];
        if (selected.contains(tab) && !tabs.contains(m_outline.parent_of(tab)) && (group || m_outline.group_of(tab)))
            move_tab_to_group(tab, group);
    }
    clear_selected_tabs();
}

void TabBar::move_tab_to_group(TabOutline::Key tab, int group)
{
    auto const order = outline_order();
    if (!order.contains(tab))
        return;

    auto const branch = m_outline.branch(tab, order);
    auto root = tab;
    while (auto parent = m_outline.parent_of(root))
        root = parent;
    auto const tree = m_outline.branch(root, order);
    auto const around = group ? group : m_outline.group_of(tab);

    // The first tab below the group, or below the tree if there is no group.
    TabOutline::Key before = 0;
    auto passed = false;
    for (auto key : order) {
        if (branch.contains(key) || m_outline.panel_of(key) != m_outline.panel_of(tab))
            continue;
        if (around ? m_outline.group_of(key) == around : tree.contains(key)) {
            passed = true;
            before = 0;
        } else if (passed && !before) {
            before = key;
        }
    }
    if (passed)
        move_tabs_before(branch, before);
    m_outline.set_parent(tab, 0);
    if (group)
        m_outline.add_to_group(tab, group);
    else
        m_outline.leave_group(tab);
    outline_changed();
}

QList<TabOutline::Key> TabBar::tabs_in_group(int group) const
{
    QList<TabOutline::Key> tabs;
    for (auto key : outline_order()) {
        if (group && m_outline.group_of(key) == group)
            tabs.append(key);
    }
    return tabs;
}

void TabBar::select_tab_other_than(QList<Tab*> const& tabs)
{
    auto* current = m_tab_widget ? m_tab_widget->tab(currentIndex()) : nullptr;
    if (!current || !tabs.contains(current))
        return;
    auto select_nearest = [&](QList<int> const& candidates) {
        int nearest = -1;
        for (auto index : candidates) {
            if (!tabs.contains(m_tab_widget->tab(index)) && (nearest < 0 || abs(index - currentIndex()) <= abs(nearest - currentIndex())))
                nearest = index;
        }
        if (nearest >= 0)
            setCurrentIndex(nearest);
        return nearest >= 0;
    };
    if (select_nearest(shown_tabs()))
        return;
    QList<int> all;
    for (int index = 0; index < count(); ++index)
        all.append(index);
    select_nearest(all);
}

void TabBar::move_tabs_to_new_window(QList<TabOutline::Key> const& selected)
{
    auto* source_window = qobject_cast<BrowserWindow*>(window());
    QList<Tab*> tabs;
    for (auto key : m_outline.branches(selected, outline_order()))
        tabs.append(reinterpret_cast<Tab*>(key));
    if (!source_window || tabs.isEmpty() || tabs.size() == count())
        return;
    clear_selected_tabs();
    source_window->detach_tabs_to_new_window(tabs, source_window->mapToGlobal(QPoint(source_window->width() / 4, source_window->height() / 4)));
}

QList<TabOutline::Key> TabBar::selected_tabs() const
{
    QList<TabOutline::Key> tabs;
    if (m_selected_tabs.isEmpty())
        return tabs;
    for (auto key : outline_order()) {
        if (m_selected_tabs.contains(key))
            tabs.append(key);
    }
    return tabs;
}

void TabBar::clear_selected_tabs()
{
    m_selection_anchor = 0;
    if (m_selected_tabs.isEmpty())
        return;
    m_selected_tabs.clear();
    update();
}

// The tab or the tabs that a row stands for, along with those folded in it.
QList<TabOutline::Key> TabBar::tabs_shown_by_row(int row) const
{
    auto const& shown = m_outline_rows[row];
    if (shown.kind == TabOutline::Row::Kind::Group)
        return shown.folded ? tabs_in_group(shown.group) : QList<TabOutline::Key> {};
    auto const order = outline_order();
    auto tab = order[shown.position];
    return shown.folded ? m_outline.branch(tab, order) : QList { tab };
}

// Returns whether the press only changed which tabs are selected, or may still drag them.
bool TabBar::select_with_modifiers(QMouseEvent const& event, int index)
{
    auto* tab = m_tab_widget->tab(index);
    if (!tab || tab_layout() == TabLayout::Horizontal || tab->is_pinned()) {
        clear_selected_tabs();
        return false;
    }

    auto adds = event.modifiers().testFlag(Qt::ControlModifier);
    if (event.modifiers().testFlag(Qt::ShiftModifier))
        select_tabs_up_to(*tab, adds);
    else if (adds)
        toggle_selected_tab(*tab);
    else if (m_selected_tabs.size() > 1 && m_selected_tabs.contains(outline_key(tab)))
        m_click_ends_selection = true;
    else {
        clear_selected_tabs();
        return false;
    }

    if (!m_selected_tabs.contains(outline_key(tab)))
        m_pressed_tab = nullptr;
    update();
    return true;
}

void TabBar::toggle_selected_tab(Tab& tab)
{
    auto key = outline_key(&tab);
    auto row = outline_row_of(m_tab_widget->index_of(&tab));
    if (row < 0)
        return;
    // The current tab counts as selected, unless it is pinned or in another panel.
    auto* current = m_tab_widget->tab(currentIndex());
    if (auto current_row = outline_row_of(currentIndex()); m_selected_tabs.isEmpty() && current_row >= 0) {
        for (auto shown : tabs_shown_by_row(current_row))
            m_selected_tabs.insert(shown);
    }

    m_selection_anchor = key;
    if (!m_selected_tabs.contains(key)) {
        for (auto shown : tabs_shown_by_row(row))
            m_selected_tabs.insert(shown);
        return;
    }
    auto remaining = m_selected_tabs;
    for (auto shown : tabs_shown_by_row(row))
        remaining.remove(shown);
    if (current == &tab && !remaining.isEmpty()) {
        // NB: Selecting another tab ends the selection, which goes on without this one.
        QList<Tab*> others;
        for (auto other : outline_order()) {
            if (!remaining.contains(other))
                others.append(reinterpret_cast<Tab*>(other));
        }
        for (int pinned = 0; pinned < pinned_tab_count(); ++pinned)
            others.append(m_tab_widget->tab(pinned));
        select_tab_other_than(others);
    }
    m_selected_tabs = remaining;
    if (m_selected_tabs.size() == 1 && m_selected_tabs.contains(outline_key(m_tab_widget->tab(currentIndex()))))
        clear_selected_tabs();
}

void TabBar::select_tabs_up_to(Tab& tab, bool keeps_others)
{
    auto to = outline_row_of(m_tab_widget->index_of(&tab));
    if (to < 0)
        return;
    auto from = m_outline_row_by_tab.value(m_selection_anchor, -1);
    if (auto current_row = outline_row_of(currentIndex()); current_row >= 0 && (from < 0 || !keeps_others))
        from = current_row;
    if (from < 0)
        from = to;
    if (!keeps_others)
        m_selected_tabs.clear();
    for (auto row = min(from, to); row <= max(from, to); ++row) {
        for (auto shown : tabs_shown_by_row(row))
            m_selected_tabs.insert(shown);
    }
    m_selection_anchor = outline_key(&tab);
}

void TabBar::close_tabs(QList<TabOutline::Key> const& keys)
{
    QList<QPointer<Tab>> tabs;
    QList<Tab*> closing;
    for (auto key : outline_order()) {
        if (!keys.contains(key))
            continue;
        tabs.prepend(reinterpret_cast<Tab*>(key));
        closing.append(reinterpret_cast<Tab*>(key));
    }
    clear_selected_tabs();
    select_tab_other_than(closing);
    for (auto const& tab : tabs) {
        if (auto index = tab ? m_tab_widget->index_of(tab) : -1; index >= 0)
            emit tabCloseRequested(index);
    }
}

bool TabBar::are_in_same_panel(Tab const& a, Tab const& b) const
{
    // NB: Pinned tabs show in every panel, so they count as being in the active one.
    auto panel_of = [&](Tab const& tab) { return tab.is_pinned() ? m_outline.active_panel() : m_outline.panel_of(outline_key(&tab)); };
    return tab_layout() == TabLayout::Horizontal || panel_of(a) == panel_of(b);
}

int TabBar::tab_to_select_after_closing(int index) const
{
    auto row = tab_layout() == TabLayout::Horizontal ? -1 : outline_row_of(index);
    if (row < 0)
        return -1;
    auto pinned_count = pinned_tab_count();
    for (int other = row + 1; other < m_outline_rows.size(); ++other) {
        if (m_outline_rows[other].kind == TabOutline::Row::Kind::Tab)
            return pinned_count + m_outline_rows[other].position;
    }
    for (int other = row - 1; other >= 0; --other) {
        if (m_outline_rows[other].kind == TabOutline::Row::Kind::Tab)
            return pinned_count + m_outline_rows[other].position;
    }
    return -1;
}

QList<int> TabBar::shown_tabs() const
{
    QList<int> tabs;
    auto fixed_count = tab_layout() == TabLayout::Horizontal ? count() : pinned_tab_count();
    for (int index = 0; index < fixed_count; ++index)
        tabs.append(index);
    if (tab_layout() == TabLayout::Horizontal)
        return tabs;
    for (auto const& row : m_outline_rows) {
        if (row.kind == TabOutline::Row::Kind::Tab)
            tabs.append(fixed_count + row.position);
    }
    return tabs;
}

QList<TabOutline::Key> TabBar::dragged_branch() const
{
    auto index = dragged_tab_index();
    if (!index.has_value() || !drags_along_outline())
        return {};
    return tabs_dragged_with(outline_key(m_tab_widget->tab(*index)));
}

QList<TabOutline::Key> TabBar::tabs_dragged_with(TabOutline::Key tab) const
{
    if (m_dragged_group)
        return tabs_in_group(m_dragged_group);
    if (m_selected_tabs.size() > 1 && m_selected_tabs.contains(tab))
        return m_outline.branches(selected_tabs(), outline_order());
    return m_outline.branch(tab, outline_order());
}

bool TabBar::is_dragged_row(TabOutline::Row const& row, QList<TabOutline::Key> const& branch, TabOutline::Order const& order) const
{
    if (branch.isEmpty())
        return false;
    if (row.kind == TabOutline::Row::Kind::Group)
        return row.group == m_dragged_group || m_dragged_whole_groups.contains(row.group);
    return branch.contains(order[row.position]);
}

QList<TabOutline::Row> TabBar::resting_rows() const
{
    auto const order = outline_order();
    auto const branch = dragged_branch();
    QList<TabOutline::Row> rows;
    for (auto const& row : m_outline_rows) {
        if (!is_dragged_row(row, branch, order))
            rows.append(row);
    }
    return rows;
}

// A dragged tab lands beside the row above it, and never below its own level. Moving the pointer sideways picks another
// level, among those that fit between the rows around it.
Optional<TabBar::OutlineDrop> TabBar::outline_drop_at(QPoint const& position) const
{
    auto dragged_index = dragged_tab_index();
    if (!dragged_index.has_value() || !drags_along_outline())
        return {};
    auto const order = outline_order();
    auto const branch = dragged_branch();
    auto const rows = resting_rows();

    OutlineDrop drop;
    drop.slot = outline_slot_at(position);
    auto const* above = drop.slot > 0 ? &rows[drop.slot - 1] : nullptr;
    auto const* below = drop.slot < rows.size() ? &rows[drop.slot] : nullptr;
    auto lowest = below && below->kind == TabOutline::Row::Kind::Tab ? below->level : 0;
    auto highest = !above ? 0 : above->kind == TabOutline::Row::Kind::Group ? 1
                                                                            : above->level + 1;
    auto is_own_panel = m_outline.active_panel() == m_panel_before_drag;
    auto own_level = is_own_panel ? m_level_before_drag : 0;
    if (!is_own_panel || drop.slot != m_slot_before_drag)
        own_level = min(own_level, max(0, highest - (above && above->kind == TabOutline::Row::Kind::Tab ? 1 : 0)));
    drop.default_level = clamp(own_level, lowest, max(lowest, highest));
    auto wanted = drop.default_level + qRound(m_drag_sideways / static_cast<qreal>(OUTLINE_DRAG_LEVEL_DISTANCE));
    drop.level = m_dragged_group ? 0 : clamp(wanted, lowest, max(lowest, highest));

    if (drop.level > 0 && above) {
        auto ancestor = above->kind == TabOutline::Row::Kind::Tab ? order[above->position] : 0;
        for (auto level = above->level; ancestor && level >= drop.level; --level)
            ancestor = m_outline.parent_of(ancestor);
        drop.parent = ancestor;
        if (!ancestor)
            drop.group = above->group;
    }
    if (below) {
        auto panel = m_outline.active_panel();
        for (auto i = below->position; i < order.size() && !drop.before; ++i) {
            if (!branch.contains(order[i]) && m_outline.panel_of(order[i]) == panel)
                drop.before = order[i];
        }
    }
    return drop;
}

qreal TabBar::current_row_shift(int row) const
{
    auto start = m_drop_preview_start.row_shifts.value(row, 0);
    return start + ((m_drop_preview_target.row_shifts.value(row, 0) - start) * m_drop_preview_progress);
}

void TabBar::drop_branch(OutlineDrop const& drop)
{
    auto const branch = dragged_branch();
    if (branch.isEmpty())
        return;
    if (drags_selected_tabs()) {
        move_tabs_before(branch, drop.before);
        m_outline.move_tabs(branch, m_outline.active_panel(), drop.parent, drop.group);
        if (drop.parent)
            m_outline.set_folded(drop.parent, false);
        return;
    }
    auto tab = branch.first();
    if (m_outline.panel_of(tab) != m_outline.active_panel())
        m_outline.move_to_panel(tab, m_outline.active_panel(), outline_order());
    move_tabs_before(branch, drop.before);
    m_outline.set_parent(tab, drop.parent);
    if (drop.parent)
        m_outline.set_folded(drop.parent, false);
    else if (drop.group)
        m_outline.add_to_group(tab, drop.group);
    else
        m_outline.leave_group(tab);
}

// The panel whose button is at a position in the tab bar, or 0.
int TabBar::panel_button_at(QPoint const& position) const
{
    auto* strip = m_tab_widget ? m_tab_widget->panel_strip() : nullptr;
    if (!strip || !strip->isVisible())
        return 0;
    return strip->panel_at(strip->mapFromGlobal(mapToGlobal(position)));
}

bool TabBar::is_more_panels_button_at(QPoint const& position) const
{
    auto* strip = m_tab_widget ? m_tab_widget->panel_strip() : nullptr;
    return strip && strip->isVisible() && strip->is_more_button_at(strip->mapFromGlobal(mapToGlobal(position)));
}

bool TabBar::toggle_fold_at(QPoint const& position)
{
    auto row = outline_row_at(position);
    if (row < 0 || !outline_fold_rect(row, pinned_region()).contains(position))
        return false;

    auto const entry = m_outline_rows[row];
    if (entry.kind == TabOutline::Row::Kind::Group) {
        toggle_group(entry.group);
        return true;
    }
    set_row_folded(row, !entry.folded);
    return true;
}

void TabBar::toggle_group(int id)
{
    if (!m_outline.group(id))
        return;
    auto group = *m_outline.group(id);
    group.folded = !group.folded;
    m_outline.update_group(group);
    outline_changed();
    painted_item_fold_changed(*this, -static_cast<PaintedItems::Id>(id));
}

}
