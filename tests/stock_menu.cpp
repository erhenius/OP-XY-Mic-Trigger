#include "../firmware/stock_menu.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

namespace {
using namespace mic_triggers::firmware::preset121;
Sidebar sidebar{};
Page stock_right{};
Rows* mic_right=nullptr;
Node left_nodes[7]{}, right_nodes[23]{};
std::map<Node*,std::string> captions;
unsigned loads=0, right_writes=0, sidebar_draws=0, right_draws=0;
bool mic_selected=false;

void bind(Rows* r) {
    ++loads;
    assert(!r->page.root && !r->page.asset->root && r->page.asset!=stock_right.asset);
    assert(std::strcmp(r->page.asset->name,"prefs_generic.svg")==0);
    r->page.root=r->page.asset->root=r;
    r->step=21*1024;
    r->key_cursor=right_nodes; r->value_cursor=right_nodes+1;
    r->scroll_cursor=right_nodes+2; r->bar=right_nodes+3; r->groove=right_nodes+4;
    for (unsigned i=0;i<9;++i) {
        r->labels[i]=right_nodes+5+i; r->values[i]=right_nodes+14+i;
    }
    r->selected_ink=0xff121212; r->normal_ink=0xfffafafa;
    mic_right=r;
}
void set(Node* n,const char* s) {
    assert(n!=sidebar.labels[0] && n!=sidebar.labels[1]);
    captions[n]=s;
    if (n!=sidebar.labels[2]) ++right_writes;
}
void move(Node* n,const i32* m) { std::memcpy(n->transform,m,sizeof(Matrix)); }
void draw(Page* p,u32 option) {
    assert(option==0);
    if (p==&sidebar.page) {
        ++sidebar_draws;
        assert(sidebar.labels[0]->visible==mic_selected && sidebar.labels[1]->visible==mic_selected);
        assert(sidebar.cursor->visible==mic_selected && sidebar.labels[2]->visible);
        assert(captions[sidebar.labels[2]]=="MicTriggs");
        if (mic_selected) assert(sidebar.cursor->transform[7]==2*sidebar.step);
    } else {
        assert(mic_right && p==&mic_right->page && p!=&stock_right);
        ++right_draws;
    }
}
}
namespace opxy { namespace platform {
template<class T> T* at(u32 address) {
    if (address==0x84eba598+0x18) return reinterpret_cast<T*>(&sidebar);
    assert(address==0x84eba598+0x50); return reinterpret_cast<T*>(&stock_right);
}
decltype(bind)* resolve(decltype(bind)*,u32 address) { assert(address==0x8c086e5c); return bind; }
decltype(draw)* resolve(decltype(draw)*,u32 address) { assert(address==0x8d51fe1c); return draw; }
decltype(move)* resolve(decltype(move)*,u32 address) { assert(address==0x8d5f06a6); return move; }
decltype(set)* resolve(decltype(set)*,u32 address) { assert(address==0x8d6011f0); return set; }
template<class F> F* stock(u32 address) { return resolve(static_cast<F*>(nullptr),address); }
}}
int main() {
    mic_triggers::firmware::StockMenu surface;
    assert(!surface.ready(false));
    sidebar.page.root=&sidebar;
    sidebar.cursor=left_nodes;
    for (unsigned i=0;i<6;++i) sidebar.labels[i]=left_nodes+i+1;
    sidebar.step=20*1024;
    sidebar.cursor->transform[7]=18037; // stock focus in transit between rows
    sidebar.cursor->visible=sidebar.labels[0]->visible=sidebar.labels[1]->visible=1;
    assert(surface.ready(false) && !surface.ready(true));
    surface.sidebar(false);
    assert(!loads && sidebar.cursor->visible && sidebar.labels[0]->visible && sidebar.labels[1]->visible);
    assert(!sidebar.labels[2]->visible && sidebar.cursor->transform[7]==18037);
    stock_right.root=&stock_right; stock_right.name="prefs_generic.svg";
    mic_selected=true;
    for (unsigned frame=0;frame<2;++frame) {
        assert(surface.ready(true));
        surface.begin_rows(3);
        surface.row(3,"transpose","-12"); surface.row(8,"mic input","");
        surface.end_rows(); surface.sidebar(true);
    }
    assert(sidebar_draws==3 && right_draws==2 && loads==1 && right_writes==3);
    assert(mic_right->labels[3]->visible && mic_right->values[3]->visible && mic_right->labels[8]->visible);
    assert(!mic_right->values[8]->visible && !mic_right->labels[0]->visible);
    assert(mic_right->values[3]->ink==mic_right->selected_ink);
    assert(mic_right->key_cursor->transform[7]==3*mic_right->step && mic_right->value_cursor->visible);
    assert(sidebar.cursor->transform[7]==18037 && !sidebar.labels[2]->visible);
    surface.begin_rows(-1); surface.row(0,"connecting to mic",""); surface.end_rows();
    assert(!mic_right->key_cursor->visible && !mic_right->labels[3]->visible);
    mic_selected=false; surface.sidebar(false);
    assert(stock_right.root==&stock_right && sidebar.cursor->visible && sidebar.labels[1]->visible);
    puts("PASS native menu text nodes, third-row cursor, frame restoration and private settings rows");
}
