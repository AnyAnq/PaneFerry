#include "switcher/session.h"
#include <array>
#include <iostream>
using namespace ferry;
int main() {
    int failures=0;
    auto check=[&](bool ok,const char* name){if(!ok){std::cerr<<name<<"\n"; ++failures;}};
    CardPosition widths[]{{0,260},{0,262},{0,120},{0,211},{0,229},{0,246},{0,260}};
    check(packRows(widths,1092,13)==2 && widths[0].row==0 && widths[1].row==0 && widths[2].row==1 &&
          widths[3].row==1 && widths[4].row==1 && widths[5].row==0 && widths[6].row==0 &&
          widths[6].left+widths[6].width==1067,"top row fills with later cards and defers the poor fits");
    CardPosition firstDoesNotFit[]{{0,445},{0,410},{0,340},{0,310}};
    check(packRows(firstDoesNotFit,1092,13)==2 && firstDoesNotFit[0].row==1 && firstDoesNotFit[1].row==0 &&
          firstDoesNotFit[3].left+firstDoesNotFit[3].width==1086,"a poorly fitting first window can move below the fullest row");
    Session s;
    s.begin({1,2,3,4,5,6,7},1,false);
    for(Id expected:{6,7,3,4,5,1,2})
        check(s.navigate(Move::next,widths) && s.target()==expected,"Tab follows packed rows left to right and wraps");
    for(Id expected:{1,5,4,3,7,6,2})
        check(s.navigate(Move::previous,widths) && s.target()==expected,"Shift+Tab retraces the packed rows");
    s.closed(6);
    check(s.navigate(Move::next,widths) && s.release()==7,"Tab skips a closed visual neighbor and commits the highlighted window");
    check(!keepPanelOpen(SwitchMode::onRelease,5000),"release mode never pins");
    check(!keepPanelOpen(SwitchMode::pinOnHold,499) && keepPanelOpen(SwitchMode::pinOnHold,500),"500 ms pin boundary");
    check(keepPanelOpen(SwitchMode::alwaysPin,0),"always pins even on immediate release");
    check(!s.begin({},0,false),"empty"); check(!s.begin({1},1,false),"pass through single foreground");
    check(s.begin({2},0,false) && s.release()==2,"desktop to single window");
    s.begin({1,2,3},1,false); check(s.release()==2 && !s.release(),"fast release once");
    s.begin({1,2,3},1,false); s.navigate(Move::next); check(s.release()==3,"two tabs before paint");
    s.begin({1,2,3},1,true); check(s.release()==3,"reverse");
    s.begin({1,2,3},1,false); s.closed(2);
    check(s.target()==3 && s.slots().size()==3 && s.slots()[1]==0,"fixed slots");
    s.presented(2); check(s.release()==0,"late paint must not confirm replacement");
    s.begin({1,2,3},1,false); s.closed(2); s.presented(3); check(s.release()==3,"shown replacement");
    s.begin({1,2,3,4},1,false); s.closed(2); s.navigate(Move::next); check(s.release()==4,"manual replacement");
    s.begin({1,2,3,4},1,false); s.closed(2); check(!s.click(1) && s.active(),"dead click"); check(s.click(3)==4 && !s.release(),"click once");
    constexpr CardPosition regular[]{{0,100,0},{110,100,0},{220,100,0},{330,100,0},{0,100,1},{110,100,1}};
    s.begin({1,2,3,4,5,6},3,false); s.navigate(Move::right,regular); check(s.target()==4,"right edge");
    s.navigate(Move::down,regular); check(s.target()==6,"partial row nearest"); s.navigate(Move::next); check(s.target()==1,"wrap");
    s.navigate(Move::previous); check(s.target()==6,"reverse wrap"); s.navigate(Move::up,regular); check(s.target()==2,"up");
    s.closed(1); s.navigate(Move::left,regular); check(s.target()==2,"left edge after close");
    constexpr CardPosition mixed[]{{0,100,0},{114,100,0},{228,350,0},{0,350,1},{364,110,1},{0,220,2}};
    s.begin({1,2,3,4,5,6},1,false); s.navigate(Move::down,mixed);
    check(s.target()==4,"down aligns card centers across variable widths");
    s.navigate(Move::right,mixed); s.closed(4);
    check(s.target()==5 && !s.navigate(Move::left,mixed),"left skips a closed card in the same row");
    s.navigate(Move::up,mixed); check(s.target()==3,"up chooses the closest live card in the preceding row");
    s.cancel(); s.presented(2); check(s.release()==0,"stale frame after cancel");
    s.begin({1,2},1,false); s.closed(2); s.closed(1); check(!s.active() && !s.release(),"all closed");
    constexpr std::array<std::wstring_view,5> apps{L"editor",L"editor",L"browser",L"editor",L""};
    constexpr Id order[]{1,2,3,4,5};
    s.begin({1,2,3,4,5},1,false); s.groupBy(order,apps);
    check(s.slots()==std::vector<Id>{2,3,5} && s.target()==2 && s.groupSize(0)==3 && s.windowCount()==5,
          "overview groups apps and preserves the quick gesture's target");
    const auto members=s.groupMembers(0);
    check(members.size()==3 && members[0]==1 && members[1]==2 && members[2]==4 && s.target()==2,
          "reading inline members preserves their recency order and keyboard choice");
    s.navigate(Move::next); check(s.target()==3,"overview navigation moves between apps");
    check(s.enterGroup(0) && s.inGroup() && s.slots()==std::vector<Id>{1,2,4} && s.target()==2,
          "group opens its windows in recency order with its preview selected");
    s.navigate(Move::next);
    check(s.leaveGroup() && !s.inGroup() && s.target()==4,"back keeps the selected group and member");
    check(s.closed(1) && s.groupSize(0)==2 && s.windowCount()==4,"closing a hidden member updates the group count");
    s.closed(4); s.presented(4);
    check(s.target()==2 && s.groupSize(0)==1 && s.release()==0,"a replacement group preview requires presentation");
    s.begin({1,2,3,4,5},1,false); s.groupBy(order,apps); s.enterGroup(0);
    s.closed(1); s.closed(2); s.closed(4);
    check(!s.inGroup() && s.target()==3 && s.groupSize(0)==0 && s.release()==0,
          "the last member closing returns to the overview without committing a different app");
    s.begin({1,2,3,4,5},1,false); s.groupBy(order,apps); s.enterGroup(0);
    check(s.click(2)==4 && !s.active(),"clicking an expanded member commits its own window once");
    s.begin({1,2,3,4,5},1,false); s.groupBy(order,apps); s.enterGroup(0); s.navigate(Move::next);
    constexpr std::array<std::wstring_view,5> ungrouped{}; s.groupBy(order,ungrouped);
    check(!s.inGroup() && s.slots().size()==5 && s.target()==4,"live ungrouping preserves the selected window");
    s.begin({1,2,3,4,5},1,false); s.groupBy(order,apps); s.enterGroup(0);
    s.closed(1,true); s.closed(2,true);
    check(s.inGroup() && s.slots()==std::vector<Id>{4} && s.target()==4,"requested closes compact the group detail around its remaining member");
    s.closed(4,true);
    check(!s.inGroup() && s.slots()==std::vector<Id>{3,5} && s.target()==3 && !s.release(),"closing the final group member compacts the overview without authorizing a switch");
    s.begin({1,2,3,4,5},1,false); s.groupBy(order,apps);
    s.closed(2,true);
    check(s.target()==1 && s.groupSize(0)==2 && s.groupMembers(0).size()==2,"closing an inline representative keeps its surviving group");
    s.begin({1,2,3,4},1,false); s.closed(3); s.closed(1,true);
    check(s.target()==2 && s.selected()==0 && s.slots()==std::vector<Id>{2,0,4},"an explicit close preserves other incidental vacancies and the keyboard selection");
    std::cout<<(failures?"FAIL":"PASS")<<" session rules\n"; return failures?1:0;
}
