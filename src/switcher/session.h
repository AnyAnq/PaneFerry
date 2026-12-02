#pragma once
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace ferry {
using Id = std::uintptr_t;
enum class Move { next, previous, left, right, up, down };
enum class SwitchMode : unsigned { onRelease, pinOnHold, alwaysPin };
enum class GroupDisplay : unsigned { page, hover };
inline constexpr unsigned PinHoldMs = 500;
constexpr bool keepPanelOpen(SwitchMode mode, unsigned heldMs) {
    return mode == SwitchMode::alwaysPin || (mode == SwitchMode::pinOnHold && heldMs >= PinHoldMs);
}
struct CardPosition {
    float left{}, width{};
    int row{};
    float center() const { return left+width/2; }
};
int packRows(std::span<CardPosition> cards, int available, int gap);

class Session {
public:
    bool begin(std::vector<Id> order, Id foreground, bool reverse);
    bool active() const { return selected_ >= 0; }
    int selected() const { return selected_; }
    Id target() const { return active() ? slots_[selected_] : 0; }
    const std::vector<Id>& slots() const { return slots_; }
    bool navigate(Move move, std::span<const CardPosition> positions={});
    void groupBy(std::span<const Id> order, std::span<const std::wstring_view> appKeys);
    bool inGroup() const { return expanded_ >= 0; }
    std::span<const Id> groupMembers(int slot) const;
    int groupSize(int slot) const;
    int windowCount() const;
    bool enterGroup(int slot);
    bool leaveGroup();
    bool closed(Id id, bool compact=false);
    void presented(Id id);
    Id release();
    Id click(int slot);
    void cancel();
private:
    int cycle(int from, int delta, std::span<const CardPosition> positions={}) const;
    void showOverview(int slot);
    struct Group {
        std::vector<Id> members;
        Id representative;
    };
    std::vector<Id> slots_;
    std::vector<Group> groups_;
    int expanded_ = -1;
    int selected_ = -1;
    bool mayCommit_ = false;
};
}
