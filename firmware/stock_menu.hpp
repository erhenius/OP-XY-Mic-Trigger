#pragma once
#include <stock.hpp>

namespace mic_triggers { namespace firmware {

// The OS 1.2.1 preset page renders prefs_left_menu.svg and prefs_generic.svg.
// Keep its text nodes and their native fonts, baselines, spacing and colours.
namespace preset121 {
using u32 = opxy::u32;
using i32 = opxy::i32;
using u8 = opxy::u8;
using Matrix = i32[9]; // 10-bit fixed-point, row-major
struct Node {
    u32 vtable;
    Matrix transform;
    u8 geometry[0x5c-0x28];
    u8 visible;
    u8 style[0x68-0x5d];
    u32 ink;
};
struct Asset { void* root; const char* name; };
struct Page {
    void* vtable;
    const char* name;
    void* root;
    u32 id;
    Asset* asset;
    u32 flags;
};
struct Sidebar {
    Page page;
    Node* cursor;
    Node* labels[6];
    i32 step;
};
struct Rows {
    Page page;
    i32 step, scroll;
    Node* key_cursor;
    Node* value_cursor;
    Node* scroll_cursor;
    Node* bar;
    Node* groove;
    Node* labels[9];
    Node* values[9];
    u32 selected_ink, normal_ink;
};
static_assert(__builtin_offsetof(Node,visible)==0x5c && __builtin_offsetof(Node,ink)==0x68,"stock SVG node");
static_assert(sizeof(void*)!=4 || (__builtin_offsetof(Sidebar,step)==0x34 &&
              __builtin_offsetof(Rows,labels)==0x34 && __builtin_offsetof(Rows,normal_ink)==0x80),"stock preferences ABI");

}

class StockMenu {
    using Node=preset121::Node;
    using Page=preset121::Page;
    using Sidebar=preset121::Sidebar;
    using Rows=preset121::Rows;
    using Matrix=preset121::Matrix;
    using u8=opxy::u8;
    using u32=opxy::u32;
    using i32=opxy::i32;
    static Sidebar& left() { return *opxy::platform::at<Sidebar>(0x84eba598+0x18); }
    static void paint(Page& page) {
        opxy::platform::stock<void(Page*,u32)>(0x8d51fe1c)(&page,0);
    }
    static void transform(Node* n,const Matrix& m) {
        opxy::platform::stock<void(Node*,const i32*)>(0x8d5f06a6)(n,m);
    }
    static void move_cursor(Node* n,i32 y) {
        const Matrix offset={1024,0,0,0,1024,0,0,y,1024};
        transform(n,offset);
    }
    static void text(Node* n,const char* value) {
        opxy::platform::stock<void(Node*,const char*)>(0x8d6011f0)(n,value);
    }

    // Only the Mic pane owns these right-hand nodes. Keep their shaped glyphs
    // across frames while the level indicator or another row changes.
    struct Caption {
        char previous[32]{};
        void show(Node* n,const char* value) {
            n->visible=*value!=0;
            if (!n->visible) return;
            bool changed=false;
            for (unsigned i=0;i<sizeof previous;++i) {
                const char c=value[i];
                if (previous[i]!=c) changed=true;
                previous[i]=c;
                if (!c) {
                    if (changed) text(n,value);
                    return;
                }
            }
            previous[0]=0;
            text(n,value);
        }
    };
    Rows rows_{};
    preset121::Asset resource_{};
    Caption labels_[9]{}, values_[9]{};
    int focus_=0;
public:
    bool ready(bool selected) {
        const Sidebar& l=left();
        if (!l.page.root || !l.cursor || !l.labels[0] || !l.labels[1] || !l.labels[2]) return false;
        if (!selected || rows_.page.root) return true;
        const Page& stock_page=*opxy::platform::at<Page>(0x84eba598+0x50);
        if (!stock_page.root || !stock_page.name) return false;
        // A private resource handle makes the stock loader parse a separate
        // SVG tree. Stock's Mod values remain available on the very next turn.
        resource_.name=stock_page.name;
        rows_.page=stock_page;
        rows_.page.root=nullptr;
        rows_.page.asset=&resource_;
        rows_.page.flags=0;
        opxy::platform::stock<void(Rows*)>(0x8c086e5c)(&rows_);
        return rows_.page.root!=nullptr;
    }
    void sidebar(bool selected) {
        Sidebar& l=left();
        Node* third=l.labels[2];
        const u8 first=l.labels[0]->visible, second=l.labels[1]->visible;
        const u8 was_visible=third->visible, cursor=l.cursor->visible;
        Matrix original;
        if (selected) {
            __builtin_memcpy(original,l.cursor->transform,sizeof original);
            move_cursor(l.cursor,2*l.step);
        } else {
            // Stock has already painted these three objects this frame.
            l.labels[0]->visible=l.labels[1]->visible=0;
        }
        l.cursor->visible=selected;
        text(third,"MicTriggs");
        third->visible=1;
        paint(l.page);
        if (selected) transform(l.cursor,original);
        l.cursor->visible=cursor;
        third->visible=was_visible;
        l.labels[0]->visible=first;
        l.labels[1]->visible=second;
    }
    void begin_rows(int focus) {
        focus_=focus;
        rows_.scroll_cursor->visible=rows_.bar->visible=rows_.groove->visible=0;
        rows_.key_cursor->visible=rows_.value_cursor->visible=focus>=0;
        if (focus>=0) {
            move_cursor(rows_.key_cursor,focus*rows_.step);
            move_cursor(rows_.value_cursor,focus*rows_.step);
        }
        for (unsigned i=0;i<9;++i) rows_.labels[i]->visible=rows_.values[i]->visible=0;
    }
    void row(unsigned i,const char* label,const char* value) {
        rows_.values[i]->ink=int(i)==focus_ ? rows_.selected_ink : rows_.normal_ink;
        labels_[i].show(rows_.labels[i],label);
        values_[i].show(rows_.values[i],value);
    }
    void end_rows() { paint(rows_.page); }
};
}}
