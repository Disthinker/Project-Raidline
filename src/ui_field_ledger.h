#pragma once

#include "texture.h"
#include "ui_field_canvas.h"
#include <optional>
#include <SDL3/SDL.h>
#include <algorithm>
#include <memory>

// Static materials are rasterized once at the field.rml logical resolution.
// All item contents, counts and input targets remain owned by the page.
namespace field_ledger {
class Artwork {
    SDL_Rect area;
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image;
    Uint32 seed{0x3141U};

    void box(int x,int y,int w,int h,Uint32 rgb,Uint8 a=255) {
        const SDL_Rect rect{x-area.x,y-area.y,w,h};
        SDL_FillSurfaceRect(image.get(),&rect,
            SDL_MapSurfaceRGBA(image.get(),Uint8(rgb>>16),Uint8(rgb>>8),Uint8(rgb),a));
    }
    void bevel(int x,int y,int w,int h,Uint32 c,Uint8 a=255) {
        box(x+4,y,w-8,h,c,a);
        box(x+2,y+2,w-4,h-4,c,a);
        box(x,y+4,w,h-8,c,a);
    }
    int pick(int n) {
        seed=1664525U*seed+1013904223U;
        return int((seed>>8)%n);
    }
    void stamp(int x,int y) {
        box(x,y+2,32,30,0x1c1919);
        box(x,y,32,30,0x773930);
        box(x+2,y+2,28,26,0x91483c);
    }
    void ledger();
    void loot(FieldLootKind kind);
    void folio();
    void clasp();

public:
    explicit Artwork(SDL_Rect r) : area(r),
        image(SDL_CreateSurface(r.w,r.h,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface) {}
    Texture render(SDL_Renderer *renderer, bool warehouse, std::optional<FieldLootKind> kind = {}) {
        if (!image) return {};
        SDL_FillSurfaceRect(image.get(),nullptr,0);
        if (kind) loot(*kind);
        else if (warehouse) ledger();
        else folio();
        Texture texture{SDL_CreateTextureFromSurface(renderer,image.get())};
        if (!texture.valid() || !SDL_SetTextureScaleMode(texture.get(),SDL_SCALEMODE_NEAREST) ||
            !SDL_SetTextureBlendMode(texture.get(),SDL_BLENDMODE_BLEND)) return {};
        return texture;
    }
};

inline Texture makeBacking(SDL_Renderer *renderer) {
    return Artwork({819,92,450,570}).render(renderer,true);
}
inline Texture makeFolio(SDL_Renderer *renderer) {
    return Artwork({0,85,811,580}).render(renderer,false);
}

inline void Artwork::ledger() {
    // Quarter-sawn timber, with a dark lower edge and worn brass corner caps.
    bevel(836,103,432,555,0x080709,92);
    bevel(837,101,427,554,0x080709,155);
    bevel(834,96,425,555,0x130f10);
    bevel(836,98,421,551,0x473126);
    bevel(836,98,421,546,0x946446);
    bevel(838,100,417,542,0x704a35);
    constexpr Uint32 grain[]{0x583727,0x855737,0x79513a,0x64402d,0x946548,0x684331};
    for (int y=102;y<641;y+=2) {
        for (int x=839+pick(23);x<1254;) {
            const int w=std::min(1254-x,6+pick(83));
            const auto c=grain[pick(6)];
            box(x,y,w,2,c);
            if (pick(4)==0) box(x+w/2,y-2,w/2,2,c);
            x+=w+pick(27);
        }
    }
    for (int y : {202,336,493,604}) {
        box(837,y,418,2,0x402b23);
        box(839,y+2,414,2,0x98674a);
    }
    for (int x : {837,1232}) for (int y : {98,626}) {
        const bool right=x>1000, bottom=y>300;
        box(x,y,24,18,0x382b24);
        box(x+2,y,20,16,0x77634a);
        box(x+2,y+(bottom?14:0),20,2,0xb89967);
        box(x+(right?20:2),y,2,16,0x9e8158);
        const int sx=x+(right?13:5), sy=y+(bottom?6:4);
        box(sx,sy,6,6,0x30261f);
        box(sx,sy,4,2,0xd1b27a);
        box(sx+2,sy+4,4,2,0x967953);
    }
    // Ragged leaves on the fore edge. The dark cover keeps pale labels legible.
    box(845,116,396,524,0x332820);
    box(844,115,394,522,0x88755a);
    box(844,116,392,519,0xc1a882);
    box(844,115,390,518,0x73604e);
    box(843,114,389,517,0xad997b);
    for (int i=0;i<38;++i) {
        box(1230+pick(4)*2,124+pick(441),2,6+pick(52),0x8e7659);
        box(857+pick(290),629+pick(4)*2,12+pick(67),2,0x8a7258);
    }
    box(843,112,387,518,0x181617);
    box(845,114,383,514,0x292825);
    box(847,116,379,510,0x302e29);
    for (int i=0;i<320;++i)
        box(849+pick(365),119+pick(504),2+pick(10),2,pick(2)?0x34322d:0x2c2a26);
    box(849,118,2,505,0x453c32);
    box(1222,118,2,505,0x483f33);
    // A dog-eared corner catches light above the exposed leaf underneath.
    for (int i=0;i<11;++i) {
        const int x=1206+i*2;
        box(x,626-i*2,2,i*2+2,0x695943);
        box(x,628-i*2,2,i*2+2,0x998468);
        box(x,606,2,20-i*2,0x201d1a);
        box(x,608,2,20-i*2,0xbda785);
        box(x,608,2,2,0xd2bd98);
    }
    box(853,187,364,364,0x191818);
    box(854,188,362,362,0x776650);
    box(895,589,92,2,0x655543);
    box(1083,589,92,2,0x655543);
    // A cloth index flag trapped between the pages and the timber back.
    box(1155,631,30,15,0x3d2321);
    for (int i=0;i<7;++i) {
        const int length=i<4?24-i*2:12+i*2;
        box(1155+4*i,630,4,length,i==0?0xb2584a:i==6?0x652a2a:0x8e3933);
    }
    box(1155,630,28,4,0x5a2826);
    // A worn inventory stamp, no language-dependent lettering baked in.
    stamp(857,122);
    box(863,132,20,12,0xdfc8a2);
    box(865,134,16,8,0x824037);
    box(863,129,20,2,0xdfc8a2);
    box(869,134,8,2,0xdfc8a2);
    box(865,142,16,2,0xc7ad89);
    // Paired, punched binding loops. Highlights turn around the metal.
    for (int y : {143,173,350,380,557,587}) {
        box(832,y+4,22,8,0x1f1a18);
        bevel(841,y-3,12,14,0x675441);
        box(843,y-1,8,10,0x111214);
        box(825,y,24,8,0x161719);
        box(827,y-2,20,10,0x383538);
        box(825,y,4,6,0x5c5650);
        box(829,y-2,16,6,0x847c6c);
        box(831,y-2,8,2,0xd2c3a4);
        box(839,y,6,2,0xa99f8e);
        box(845,y+2,2,4,0x6c6358);
    }
}

// The empty detail area is the flap of the equipment pouch. The actual
// hover card covers the clasp without changing any slot or drop geometry.
inline void Artwork::clasp() {
    bevel(35,105,268,133,0x191817);
    bevel(37,107,264,126,0x665845);
    bevel(39,109,260,121,0x464438);
    for (int y=112;y<229;y+=4) {
        for (int x=42+(y%8);x<294;x+=8)
            box(x,y,4,2,pick(3)?0x484639:0x414034);
    }
    for (int i=0;i<6;++i) {
        box(39+i*4,209+i*4,260-i*8,4,0x39372f);
        box(39+i*4,213+i*4,260-i*8,4,0x211f1a);
        box(39+i*4,209+i*4,4,4,0x79684e);
        box(295-i*4,209+i*4,4,4,0x79684e);
    }
    box(61,227,216,2,0x746448);
    for (int x=49;x<286;x+=10) {
        box(x,115,6,2,0x8a795c);
        box(x,215,6,2,0x77684e);
    }
    // Two sewn webbing loops under the flap.
    for (int x : {59,231}) {
        box(x,122,48,84,0x302f27);
        box(x+2,124,44,78,0x514e3e);
        for (int dx=4;dx<44;dx+=4) box(x+dx,124,2,78,0x494536);
        for (int y : {128,190}) {
            box(x+2,y,44,8,0x3d3a2d);
            for (int dx=4;dx<42;dx+=8) box(x+dx,y+2,4,2,0x807158);
        }
    }
    // Worn leather tongue, paired eyelets and squared brass roller.
    bevel(132,106,76,126,0x1c1817);
    bevel(134,106,70,122,0x5e382b);
    bevel(138,106,62,118,0x704735);
    box(144,106,50,116,0x563829);
    for (int y=110;y<219;y+=10)
        for (int x : {140,196}) box(x,y,2,6,0xa17a54);
    for (int y : {116,133,206}) {
        bevel(163,y,12,10,0x8d6b46);
        box(165,y,8,8,0x281f19);
        box(167,y+2,4,4,0x130f0f);
    }
    bevel(119,145,102,56,0x151412);
    bevel(121,143,96,54,0x47382a);
    bevel(123,145,92,48,0x95784d);
    bevel(125,147,88,42,0xb39968);
    bevel(129,151,80,34,0x41372b);
    box(133,155,72,26,0x261c16);
    box(137,155,64,26,0x543425);
    box(143,155,52,26,0x402a20);
    box(131,145,42,2,0xd3b582);
    box(123,151,2,22,0xc4a875);
    box(129,185,78,4,0x7d633e);
    box(163,161,12,29,0x231e18);
    box(165,159,8,28,0x8d714a);
    box(165,159,4,24,0xc3a470);
    box(115,159,8,16,0x53422d);
    box(215,159,8,16,0x53422d);
    // Break up the silhouette with worn spots on the tongue and the roller.
    for (int i=0;i<8;++i) {
        box(147+i*2,109+i*2,4,2,0x684431);
        box(189-i*2,213+i,3,2,0x72503b);
    }
    box(141,155,54,4,0x302017);
    box(154,159,6,22,0x503426);
    box(169,158,4,6,0xcab17e);
    box(185,145,20,2,0xd2b583);
    box(125,177,4,6,0x896d45);
    box(209,155,4,6,0xb1996e);
    box(191,189,12,2,0x614f38);
    for (int i=0;i<3;++i) {
        box(139+i*2,149-i*2,6,2,0xe0c28f);
        box(149+i*2,149-i*2,2,2,0xe0c28f);
    }
    // Faded unit stripes on one webbing loop.
    for (int i=0;i<6;++i) {
        box(65+i*4,147+i*2,4,6,0x8c4236);
        box(65+i*4,159+i*2,4,6,0x783d32);
    }
}

inline void Artwork::folio() {
    const auto sewnFrame=[this](int x,int w,Uint32 edge,Uint32 leather,Uint32 thread) {
        constexpr int y=96,h=554;
        bevel(x+4,y+6,w,h,0x070606,130);
        bevel(x,y,w,h,0x171416);
        bevel(x+2,y+2,w-4,h-6,edge);
        bevel(x+4,y+4,w-8,h-11,leather);
        // Reveal the actual RmlUi panel and localized text inside the welt.
        box(x+13,y+12,w-26,h-26,0,0);
        for (int dx=14;dx<w-14;dx+=10)
            for (int dy : {6,h-10}) box(x+dx,y+dy,6,2,thread);
        for (int dy=16;dy<h-16;dy+=10)
            for (int dx : {6,w-8}) box(x+dx,y+dy,2,6,thread);
        for (int dx : {5,w-13}) for (int dy : {5,h-15}) {
            box(x+dx-1,y+dy-1,10,10,0x2b241e);
            box(x+dx,y+dy,8,8,0x907450);
            box(x+dx,y+dy,6,2,0xcdb07a);
            box(x+dx+2,y+dy+3,4,2,0x493e2d);
        }
    };
    sewnFrame(18,296,0x6d5a43,0x43372d,0x948062);
    clasp();
    box(36,243,264,2,0x665640);
    box(36,245,264,2,0x191718);
    // Stitched vest insignia.
    stamp(40,253);
    for (int x : {48,60}) box(x,259,4,6,0xdfc8a2);
    box(48,265,16,8,0xdfc8a2);
    box(46,269,20,8,0xdfc8a2);
    box(52,265,8,2,0x91483c);
    box(46,269,20,2,0x91483c);
    for (int x : {50,54,58}) box(x,271,2,4,0x91483c);
    box(40,289,252,2,0x675741);
    // The log is a folded stack stitched into a red-brown leather cover.
    sewnFrame(326,474,0x77513d,0x513428,0x987254);
    box(338,107,450,533,0x191615);
    box(340,109,446,529,0x9a815e);
    box(342,111,442,525,0x65513f);
    box(342,111,440,523,0x2a251f);
    box(344,113,436,521,0,0);
    box(780,113,3,521,0x554638);
    for (int i=0;i<22;++i)
        box(784,116+pick(475),2,4+pick(30),0xbba27c);
    for (int y : {140,170,348,378,556,586}) {
        // Flat brass staples contrast with the ledger's round steel loops.
        box(322,y+3,24,8,0x1b1714);
        box(340,y-2,7,10,0x171416);
        box(322,y,22,7,0x604e39);
        box(324,y,18,4,0x99805a);
        box(326,y,10,2,0xd1b786);
        box(338,y+2,4,2,0xb79a6a);
    }
    // A miniature rucksack, printed on the same ink pad as the other headers.
    stamp(351,122);
    box(363,126,8,6,0xdfc8a2);
    box(365,128,4,4,0x91483c);
    box(359,130,16,16,0xdfc8a2);
    box(361,134,12,4,0x91483c);
    box(365,133,4,3,0xdfc8a2);
    box(361,140,12,4,0x91483c);
    for (int x : {355,377}) box(x,136,2,8,0xdfc8a2);
    // Worn paper fibres below the heading, behind the changing rows.
    for (int i=0;i<270;++i) {
        const int x=346+pick(420), y=177+pick(451);
        box(x,y,2+pick(10),2,pick(2)?0x34322d:0x2c2a26);
    }
    // Frayed cloth repair on the top, clear of both language variants.
    for (int i=0;i<19;++i) {
        const int y=99+i/5+pick(2)*2;
        box(563+i*4,y+2,4,14,0x221e1b);
        box(563+i*4,y,4,12+pick(3),pick(3)?0x827050:0x756446);
        box(563+i*4,y,4,2,0x9a855d);
    }
}
// Patinated steel, reinforced freight or a stitched recovery pouch. Coordinates
// share the 450 x 570 tray, leaving the exact same aperture for every source.
inline void Artwork::loot(FieldLootKind kind) {
    const bool bag=kind==FieldLootKind::PersonalEffects;
    const bool freight=kind==FieldLootKind::Freight;
    const Uint32 shell=bag ? 0x533e34 : freight ? 0x525342 : 0x494e4a;
    const Uint32 light=bag ? 0x987350 : freight ? 0x928966 : 0x888773;
    const Uint32 dark=bag ? 0x332624 : freight ? 0x32352b : 0x2b302f;
    const Uint32 lining=bag ? 0x362b28 : freight ? 0x33332b : 0x2c3030;
    const Uint32 ink=0x171516;
    bevel(833,106,426,550,0x080709,145);
    bevel(827,98,424,551,ink);
    bevel(830,101,418,543,light);
    bevel(832,104,414,538,shell);
    box(833,637,412,5,dark);
    bevel(842,114,388,516,dark);
    bevel(844,116,383,511,ink);
    bevel(846,118,379,506,lining);
    for (int i=0;i<410;++i) {
        const int x=850+pick(356), y=120+pick(495);
        box(x,y,2+pick(12),2,pick(2)?lining+0x040302:lining-0x040303);
    }
    // Recess with a lip. On a short last page the slats make it clear where
    // the interactive cells stop, without continuing the grid into dead space.
    bevel(850,184,370,371,ink);
    box(852,186,366,367,dark);
    for (int y=192;y<550;y+=12) {
        box(856,y,358,6,lining-0x090907);
        box(856,y+6,358,2,lining+0x080806);
    }
    box(852,552,366,2,light);
    const auto stud=[&](int x,int y) {
        box(x,y,8,9,ink);
        box(x,y,8,6,light);
        box(x+2,y+2,4,2,dark);
    };
    if (bag) {
        // Waxed canvas gussets, welt and staggered teeth round the opening.
        for (int y=116;y<632;y+=10) {
            box(835,y,2,6,light);
            box(1241,y,2,6,light);
        }
        for (int x=842;x<1236;x+=10) {
            box(x,108,6,2,light);
            box(x,633,6,2,light);
        }
        for (int x : {842,1225}) {
            box(x-3,126,10,488,ink);
            for (int y=127;y<610;y+=8) {
                box(x-3,y,6,3,0xb09366);
                box(x+1,y+4,6,3,0x806649);
            }
        }
        // Leather tabs and the zip pull on the open side.
        for (int y : {156,500}) {
            bevel(1233,y+3,22,76,ink);
            bevel(1233,y,22,76,0x694330);
            box(1236,y+4,2,68,light);
            box(1250,y+4,2,68,dark);
            stud(1240,y+10);
            stud(1240,y+56);
        }
        bevel(1220,118,18,29,ink);
        bevel(1222,118,14,26,0xb3976d);
        bevel(1224,128,10,14,dark);
        box(1227,137,4,19,0xbba780);
        bevel(1221,150,16,39,ink);
        bevel(1223,150,12,36,0x936343);
        box(1226,153,6,5,ink);
        // A faded cloth patch and dried stains along its edge.
        for (int i=0;i<24;++i) {
            int x=1073+i*5;
            box(x,112+pick(4),5,6+pick(5),pick(3)?0x74372e:0x61332e);
        }
        for (int i=0;i<71;++i) {
            int x=872+pick(68), y=593+pick(29);
            box(x,y,2+pick(6),2+pick(5),pick(3)?0x512b29:0x69302a);
        }
        for (int i=0;i<3;++i)
            for (int j=0;j<9;++j)
                box(1140+i*14+j*3,621-j*3,4+pick(4),4,0x743630);
        // Pair of stamped identity tags.
        stamp(855,123);
        box(863,129,10,15,0xbfa27e);
        box(869,132,11,15,0x683728);
        box(871,132,9,15,0xead6ac);
        box(874,134,3,3,0x673f30);
        box(873,141,5,2,0x927252);
        box(873,144,5,1,0x927252);
    } else {
        // Worn e-coat, angle irons and deep ribs down each edge.
        for (int i=0;i<154;++i) {
            const int x=842+pick(385);
            box(x,pick(2)?104+pick(9):628+pick(10),2+pick(10),2,pick(2)?light:dark);
        }
        for (const int x : {830,1230}) {
            for (const int y : {107,603}) {
                bevel(x-3,y,22,39,ink);
                bevel(x-2,y-2,20,36,light);
                box(x,y,16,30,shell);
                stud(x+4,y+5);
                stud(x+4,y+19);
            }
            for (int y : {159,322,484}) {
                bevel(x+1,y,15,107,dark);
                box(x+2,y+3,11,99,ink);
                box(x+4,y+6,7,96,shell);
                box(x+4,y+6,2,93,light);
            }
        }
        const auto bars=[&](int x,int y,int count,Uint32 paint) {
            for (int i=0;i<count;++i)
                for (int j=0;j<5;++j) box(x+i*15-j*2,y+j*2,8,2,paint);
        };
        // Folded carrying grip.
        bevel(976,615,118,36,ink);
        bevel(980,618,110,31,dark);
        bevel(988,621,94,20,ink);
        box(985,636,100,8,light);
        box(985,640,100,6,shell);
        for (int x=1004;x<1068;x+=5) box(x,636,3,10,dark);
        if (freight) {
            box(851,103,365,11,0x272823);
            bars(861,103,24,0xba8848);
            bars(873,610,5,0xac8149);
            bars(1145,610,5,0xac8149);
            for (int x : {895,1139}) {
                bevel(x,96,42,25,ink);
                box(x+3,97,36,17,0x907453);
                box(x+5,97,32,4,0xd0ac74);
                box(x+8,107,26,6,0x4b4033);
            }
            // Ochre corner plate, open padlock.
            bevel(855,123,32,31,ink);
            bevel(855,122,32,30,0xad753d);
            box(863,135,16,12,0x281f18);
            box(866,128,3,9,0x281f18);
            box(868,126,9,3,0x281f18);
            box(876,128,3,4,0x281f18);
            box(870,139,3,5,0xe6bd74);
        } else {
            for (int x : {863,1133})
                for (int i=0;i<6;++i) {
                    box(x+i*13,609,8,11,ink);
                    box(x+i*13,619,8,2,0x626257);
                }
            // Flaking oxide paint and stencilled stripes.
            for (int i=0;i<145;++i) {
                int x=pick(2)?840+pick(48):1168+pick(63);
                int y=pick(2)?105+pick(15):623+pick(16);
                box(x,y,2+pick(7),2+pick(4),pick(3)?0x664031:0x935338);
            }
            bars(1002,105,5,0x913e33);
            stamp(855,123);
            box(861,132,20,13,0xe5cea3);
            box(863,129,16,3,0xe5cea3);
            box(863,135,16,8,0x65382b);
            box(869,134,4,5,0xe5cea3);
        }
        for (int x : {873,1157}) {
            bevel(x,624,37,27,ink);
            box(x+3,625,31,20,light);
            box(x+5,627,27,18,dark);
            box(x+9,625,19,13,freight?0xc6a367:0xa49b83);
            box(x+9,632,19,7,freight?0x85693e:0x716b58);
            box(x+11,640,15,3,ink);
        }
    }
    box(898,589,85,2,dark+0x171410);
    box(1087,589,85,2,dark+0x171410);
}

} // namespace field_ledger
