#include "app/version.h"
#include <array>
int main() {
    std::array<unsigned,3> v{},next{};
    return !(parseVersion(L"v0.1.9",v) && parseVersion(L"0.1.10",next) && next>v &&
             !parseVersion(L"v1.2",v) && !parseVersion(L"v1.2.3-beta",v) &&
             !parseVersion(L"v999999999999.2.3",v));
}
