#pragma once
#include <cosmos/keymap.hpp>

namespace input {

template <u32 ROOM>
class KeysAhead {
public:
    bool any() const { return count_ != 0; }
    void clear() { from_ = count_ = 0; skipping_ = false; }

    void put(const Key& k) {
        const bool ends = k.sym == Sym::Enter;
        if (skipping_) {
            skipping_ = !ends;
            return;
        }
        if (count_ == ROOM) {
            while (count_ && at(count_ - 1).sym != Sym::Enter) --count_;
            skipping_ = !ends;
            return;
        }
        at(count_++) = k;
    }

    bool take(Key& k) {
        if (!count_) return false;
        k = at(0);
        from_ = (from_ + 1) % ROOM;
        --count_;
        return true;
    }

private:
    Key& at(u32 i) { return key_[(from_ + i) % ROOM]; }

    Key key_[ROOM];
    u32 from_ = 0;
    u32 count_ = 0;
    bool skipping_ = false;
};

}
