#include "switcher/session.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <utility>

namespace ferry {
int packRows(std::span<CardPosition> cards, int available, int gap) {
    if(cards.empty() || available<=0) return 0;
    for(auto& card:cards) {
        card.width=std::clamp(std::round(card.width),1.f,static_cast<float>(available));
        card.row=-1;
    }
    const int budget=available+gap; // A trailing gap is never drawn.
    std::vector<int> choices(budget+1);
    const int count=static_cast<int>(cards.size());
    int remaining=count,row=0;
    for(;remaining>0;++row) {
        std::fill(choices.begin(),choices.end(),-1);
        choices[0]=-2;
        // First discovery of a width keeps the existing window order as the tie-breaker.
        for(int i=0;i<count && choices[budget]==-1;++i) {
            if(cards[i].row>=0) continue;
            const int cost=static_cast<int>(cards[i].width)+gap;
            for(int used=budget;used>=cost;--used) {
                if(choices[used]==-1 && choices[used-cost]!=-1) choices[used]=i;
            }
        }
        int used=budget;
        while(used>0 && choices[used]==-1) --used;
        while(used>0) {
            const int i=choices[used];
            cards[i].row=row;
            --remaining;
            used-=static_cast<int>(cards[i].width)+gap;
        }
        float left=0;
        for(auto& card:cards) {
            if(card.row!=row) continue;
            card.left=left;
            left+=card.width+gap;
        }
    }
    return row;
}
int Session::cycle(int from, int delta, std::span<const CardPosition> positions) const {
    const int n = static_cast<int>(slots_.size());
    if (n && positions.size()==slots_.size()) {
        auto precedes = [&](int a, int b) {
            const auto& p=positions[a];
            const auto& q=positions[b];
            const auto left=std::pair{p.row,p.left}, right=std::pair{q.row,q.left};
            return delta>0 ? left<right : left>right;
        };
        int next=-1, first=-1;
        for (int i=0; i<n; ++i) {
            if (!slots_[i]) continue;
            if (first<0 || precedes(i,first)) first=i;
            if (precedes(from,i) && (next<0 || precedes(i,next))) next=i;
        }
        return next<0 ? first : next;
    }
    for (int i = 0; i < n; ++i) {
        from = (from + delta + n) % n;
        if (slots_[from]) return from;
    }
    return -1;
}
void Session::cancel() {
    selected_ = -1;
    mayCommit_ = false;
    slots_.clear();
    groups_.clear();
    expanded_ = -1;
}
bool Session::begin(std::vector<Id> order, Id foreground, bool reverse) {
    cancel();
    slots_ = std::move(order);
    auto origin = std::find(slots_.begin(), slots_.end(), foreground);
    const int n = static_cast<int>(slots_.size());
    if (!n || (n == 1 && origin != slots_.end())) { cancel(); return false; }
    const int start = origin == slots_.end() ? (reverse ? 0 : n-1) : static_cast<int>(origin-slots_.begin());
    selected_ = cycle(start, reverse ? -1 : 1);
    mayCommit_ = active();
    return active();
}
bool Session::navigate(Move move, std::span<const CardPosition> positions) {
    if (!active()) return false;
    const int n = static_cast<int>(slots_.size());
    const int old = selected_;
    if (move == Move::next || move == Move::previous) {
        selected_ = cycle(old, move == Move::next ? 1 : -1, positions);
    } else {
        const bool horizontal=move==Move::left || move==Move::right;
        const int direction=move==Move::right || move==Move::down?1:-1;
        auto position=[&](int i) {
            // A chord can finish before the panel has a measured layout.
            return positions.size()==slots_.size()?positions[i]:CardPosition{static_cast<float>(i%3),1.f,i/3};
        };
        const auto from=position(old);
        int nearestRow=std::numeric_limits<int>::max();
        float nearestX=std::numeric_limits<float>::infinity();
        for(int i=0;i<n;++i) {
            if(!slots_[i]) continue;
            const auto card=position(i);
            const int rows=direction*(card.row-from.row);
            const float dx=card.center()-from.center();
            if(horizontal ? rows!=0 || direction*dx<=0 : rows<=0) continue;
            const float distance=std::abs(dx);
            if(rows<nearestRow || (rows==nearestRow && distance<nearestX)) {
                nearestRow=rows; nearestX=distance; selected_=i;
            }
        }
    }
    if (selected_ != old) mayCommit_ = true;
    return selected_ != old;
}
void Session::groupBy(std::span<const Id> order, std::span<const std::wstring_view> appKeys) {
    if (!active() || appKeys.size() != order.size()) return;
    const Id chosen = target();
    const auto prior = std::find(order.begin(), order.end(), chosen);
    if (prior == order.end()) return;
    groups_.clear();
    expanded_ = -1;
    std::unordered_map<std::wstring_view, size_t> byApp;
    for (size_t i = 0; i < order.size(); ++i) {
        const Id id = order[i];
        if (id && !appKeys[i].empty()) {
            auto [group, inserted] = byApp.try_emplace(appKeys[i], groups_.size());
            if (!inserted) {
                auto& existing = groups_[group->second];
                existing.members.push_back(id);
                if (id == chosen) existing.representative = id;
                continue;
            }
        }
        groups_.push_back({{id}, id});
    }
    if (groups_.size() == order.size()) {
        groups_.clear();
        slots_.assign(order.begin(), order.end());
        selected_ = static_cast<int>(prior - order.begin());
    } else {
        slots_.clear();
        for (const auto& group : groups_) slots_.push_back(group.representative);
        selected_ = static_cast<int>(std::find(slots_.begin(), slots_.end(), chosen) - slots_.begin());
    }
}
std::span<const Id> Session::groupMembers(int slot) const {
    if (inGroup() || slot < 0 || slot >= static_cast<int>(groups_.size())) return {};
    return groups_[slot].members;
}
int Session::groupSize(int slot) const {
    const auto members = groupMembers(slot);
    return static_cast<int>(members.size() - std::count(members.begin(), members.end(), Id{}));
}
int Session::windowCount() const {
    int count = 0;
    if (groups_.empty() || inGroup())
        return static_cast<int>(slots_.size() - std::count(slots_.begin(), slots_.end(), Id{}));
    for (int i = 0; i < static_cast<int>(groups_.size()); ++i) count += groupSize(i);
    return count;
}
bool Session::enterGroup(int slot) {
    if (groupSize(slot) <= 1) return false;
    const auto chosen = groups_[slot].representative;
    mayCommit_ = mayCommit_ || chosen != target();
    slots_ = groups_[slot].members;
    selected_ = static_cast<int>(std::find(slots_.begin(), slots_.end(), chosen) - slots_.begin());
    expanded_ = slot;
    return true;
}
void Session::showOverview(int slot) {
    const auto chosen = target();
    expanded_ = -1;
    slots_.clear();
    for (const auto& group : groups_) slots_.push_back(group.representative);
    selected_ = slots_[slot] ? slot : cycle(slot, 1);
    mayCommit_ = mayCommit_ && chosen == target();
    if (!active()) cancel();
}
bool Session::leaveGroup() {
    if (!inGroup()) return false;
    groups_[expanded_].representative = target();
    showOverview(expanded_);
    return true;
}
bool Session::closed(Id id, bool compact) {
    if (!active() || !id) return false;
    const auto displayed = std::find(slots_.begin(), slots_.end(), id);
    int slot = displayed == slots_.end() ? -1 : static_cast<int>(displayed - slots_.begin());
    bool found = slot >= 0;
    for (int i = 0; i < static_cast<int>(groups_.size()); ++i) {
        auto& group = groups_[i];
        auto member = std::find(group.members.begin(), group.members.end(), id);
        if (member == group.members.end()) continue;
        found = true;
        if (compact) group.members.erase(member);
        else *member = 0;
        if (group.representative == id) {
            auto next = std::find_if(group.members.begin(), group.members.end(), [](Id item) { return item != 0; });
            group.representative = next != group.members.end() ? *next : 0;
            if (!inGroup()) slots_[i] = group.representative;
            else if (!group.representative && i == expanded_) {
                showOverview(i);
                if (!active()) return true;
                slot = i;
            }
        }
        if (compact && !group.representative) {
            groups_.erase(groups_.begin()+i);
            if (i < expanded_) --expanded_;
        }
        break;
    }
    if (slot < 0) return found;
    if (slots_[slot] == id) slots_[slot] = 0;
    if (slot == selected_) {
        if (!slots_[slot]) selected_ = cycle(slot,1);
        mayCommit_ = false;
        if (!active()) { cancel(); return true; }
    }
    if (compact && !slots_[slot]) {
        slots_.erase(slots_.begin()+slot);
        if (slot < selected_) --selected_;
    }
    return true;
}
void Session::presented(Id id) { if (id && id == target()) mayCommit_ = true; }
Id Session::release() {
    Id result = mayCommit_ ? target() : 0;
    cancel(); return result;
}
Id Session::click(int slot) {
    if (!active() || slot < 0 || slot >= static_cast<int>(slots_.size()) || !slots_[slot]) return 0;
    Id result = slots_[slot]; cancel(); return result;
}
}
