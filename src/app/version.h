#pragma once
#include <array>
#include <string_view>

inline bool parseVersion(std::wstring_view text, std::array<unsigned,3>& result) {
    if(!text.empty() && (text.front()==L'v' || text.front()==L'V')) text.remove_prefix(1);
    for(size_t i=0;i<result.size();++i) {
        if(text.empty() || text.front()<L'0' || text.front()>L'9') return false;
        unsigned value=0;
        while(!text.empty() && text.front()>=L'0' && text.front()<=L'9') {
            unsigned digit=text.front()-L'0';
            if(value>(1000000-digit)/10) return false;
            value=value*10+digit; text.remove_prefix(1);
        }
        result[i]=value;
        if(i+1<result.size()) { if(text.empty() || text.front()!=L'.') return false; text.remove_prefix(1); }
    }
    return text.empty();
}
