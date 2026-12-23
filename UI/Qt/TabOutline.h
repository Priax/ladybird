#pragma once

#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>

#include <functional>
#include <optional>

namespace Ladybird {

// Arranges a window's unpinned tabs into panels, named groups and trees. The tab strip owns the order of the tabs, and
// passes it in as a list of keys.
class TabOutline {
public:
    using Key = quintptr;
    using Order = QList<Key>;

    struct Panel {
        int id { 0 };
        QString name;
        QString icon;
        QColor color;
    };

    struct Group {
        int id { 0 };
        QString name;
        QColor color;
        bool folded { false };
    };

    // Where a closed tab goes back to.
    struct Place {
        int panel { 0 };
        Key parent { 0 };
        // Its ID is 0 if the group closed along with its last tab.
        std::optional<Group> group;
    };

    struct Row {
        enum class Kind : quint8 {
            Group,
            Tab,
        };
        Kind kind { Kind::Tab };
        // The position of the tab in the order, or of the first tab of the group.
        int position { -1 };
        int group { 0 };
        int level { 0 };
        bool has_children { false };
        bool folded { false };
    };

    TabOutline();

    QList<Panel> const& panels() const { return m_panels; }
    Panel const* panel(int id) const;
    int active_panel() const { return m_active_panel; }
    void set_active_panel(int id);
    int add_panel(QString name, QString icon = {}, QColor color = {});
    void update_panel(Panel const&);
    void move_panel(int id, int index);
    // The tabs of a removed panel go to the one beside it. The last panel stays.
    bool remove_panel(int id);

    Group const* group(int id) const;
    QList<Group> groups_in_panel(int panel) const;
    int group_of(Key) const;
    // Returns 0 if there is nothing to group. The strip must then move the tabs next to each other.
    int create_group(QList<Key> const& tabs, QString name, QColor color);
    void add_to_group(Key, int group);
    void leave_group(Key);
    void update_group(Group const&);
    void remove_group(int id);

    int panel_of(Key) const;
    Key parent_of(Key) const;
    int level_of(Key) const;
    bool is_folded(Key) const;
    void set_folded(Key, bool);
    // The tab, then its descendants in the order of the strip.
    QList<Key> branch(Key, Order const&) const;

    void tab_opened(Key, Key opener, Order const&);
    void tab_closed(Key);
    void replace_tab(Key old_tab, Key new_tab);
    // Moves the whole branch of the tab.
    void move_to_panel(Key, int panel, Order const&);
    void move_group_to_panel(int group, int panel);
    void set_parent(Key, Key parent);
    // The tabs along with their descendants, in the order of the strip.
    QList<Key> branches(QList<Key> const& tabs, Order const&) const;
    // The groups that have no other tab than these.
    QSet<int> whole_groups(QList<Key> const& tabs) const;
    // Moves tabs of one panel, given along with their descendants, to a panel, and there below a parent or into a group
    // unless both are 0. The branches among them stay as they are, and so do whole groups that don't join another one.
    void move_tabs(QList<Key> const& tabs, int panel, Key parent, int group);
    // Drops the parents and groups that no longer fit the order, after tabs moved.
    void normalize(Order const&);
    // Shows the panel of the tab, and unfolds what hides it.
    void reveal(Key);

    QList<Row> rows(Order const&, Key current) const;
    int tab_count(int panel, Order const&) const;

    void remember_last_tab(Key);
    // Returns the tab last used in the panel, or its first tab, or 0 if it is empty.
    Key last_tab(int panel, Order const&) const;

    // Returns the position nearest to the wanted one where a tab can go back to its place without splitting a branch or
    // a group.
    int position_for(Place const&, Order const&, int wanted) const;
    void tab_put_back(Key, Place const&);
    QJsonObject place_to_json(Key, std::function<qint64(Key)> const& id_of) const;
    // Another window can give the same IDs to other panels and groups, so only their names count there.
    Place place_from_json(QJsonObject const&, bool same_window, Order const&, std::function<qint64(Key)> const& id_of) const;

    // Tabs are saved by the ID that the function gives, and left out if it gives 0.
    QJsonObject to_json(Order const&, std::function<qint64(Key)> const& id_of) const;
    void restore(QJsonObject const&, Order const&, std::function<qint64(Key)> const& id_of);
    // Saves tabs that leave for another window, with the groups that leave whole.
    QJsonObject leaving_tabs_to_json(QList<Key> const& tabs, std::function<qint64(Key)> const& id_of) const;
    // Puts tabs that come from another window, open or closed, back in their panels, groups and branches, and keeps what is already here.
    void adopt(QJsonObject const&, QList<Key> const& tabs, Order const&, std::function<qint64(Key)> const& id_of);

private:
    struct Entry {
        int panel { 0 };
        int group { 0 };
        Key parent { 0 };
        bool folded { false };
    };

    Key root_of(Key) const;
    bool is_descendant_of(Key, Key ancestor) const;
    void remove_empty_groups();
    // A damaged file can hold a cycle, which would hang every walk up the tree.
    void break_cycles();

    QList<Panel> m_panels;
    QHash<int, Group> m_groups;
    QHash<Key, Entry> m_entries;
    QHash<int, Key> m_last_tabs;
    int m_active_panel { 0 };
    int m_next_id { 1 };
};

}
