// X622 uses a square viewport. Keep one band in memory and redraw changed
// bands only. The last two bands are reserved for physical key hints.
#define ROWS 10
#define WIDTH 240
static const uint8_t rowY[ROWS+1]={0,28,54,73,92,116,144,163,188,216,240};
static uint16_t strip[28*WIDTH];
enum { BG, PANEL, TRACK, EDGE, MUTED, INK, LIT };
#define RGB(c) (((c)>>8 & 0xf800) | ((c)>>5 & 0x7e0) | ((c)>>3 & 31))
static const uint16_t palettes[][7]={
    {RGB(0x050200),RGB(0x090400),RGB(0x2b1000),RGB(0xce6f00),RGB(0xc97300),RGB(0xff9d00),RGB(0xffb000)},
    {RGB(0x030303),RGB(0x10100e),RGB(0x393934),RGB(0x77736b),RGB(0xaba79d),RGB(0xefe7d2),RGB(0xffffff)},
    {RGB(0xefe9df),RGB(0xf9f6f0),RGB(0xd2cabc),RGB(0x958e84),RGB(0x61594d),RGB(0x181716),RGB(0x000000)},
    {RGB(0x000600),RGB(0x001508),RGB(0x0c4120),RGB(0x148c3c),RGB(0x27be59),RGB(0x3cff6b),RGB(0xa0ffb2)}
};
static const char *themeNames[]={"琥珀","黑色","暖白","数码绿"};
static uint8_t theme, volume;
enum { PLAIN, BRAND, UP_CARD, DOWN_CARD, METER, CENTER, HEADING, CODE, WAVE };
enum { TOP=1, BOTTOM=2, FOCUS=4, BOX=8 };
typedef struct {
    uint8_t ink, style, flags, value, theme;
    char text[84], right[28];
} Line;
static Line layout[ROWS], shown[ROWS];

static unsigned glyph(unsigned cp) {
    if (cp >= 32 && cp < 127) return cp - 32;
    if (cp >= 0x2000 && cp < 0x2100) return 95 + cp - 0x2000;
    if (cp >= 0x2190 && cp < 0x21a0) return 351 + cp - 0x2190;
    if (cp >= 0x3000 && cp < 0x3100) return 367 + cp - 0x3000;
    if (cp >= 0xff00 && cp < 0xff70) return 623 + cp - 0xff00;
    if (cp >= 0x4e00 && cp < 0xa000) return 735 + cp - 0x4e00;
    if (cp == 0x25cb) return 21727;
    return '?' - 32;
}
static unsigned nextChar(const char **cursor) {
    const uint8_t *s = (const uint8_t*)*cursor;
    unsigned cp = *s++, n = cp < 128 ? 0 : cp < 224 ? 1 : cp < 240 ? 2 : 3;
    if (n) cp &= (1u << (6-n)) - 1;
    while (n--) {
        if ((*s & 192) != 128) { cp = '?'; break; }
        cp = (cp << 6) | (*s++ & 63);
    }
    *cursor = (const char*)s;
    return cp;
}
static unsigned advanceX(unsigned cp) {
    if (cp>=128 || cp=='%' || cp=='@' || cp=='W' || cp=='M' || cp=='m') return 16;
    if (cp==' ' || cp==':' || cp=='.' || cp==',' || cp=='i' || cp=='l') return 5;
    return 9;
}
static unsigned textWidth(const char *s) {
    unsigned w=0;
    while (*s) w+=advanceX(nextChar(&s));
    return w;
}
static const char *line(unsigned row, unsigned ink, const char *s) {
    Line *a=layout+row;
    a->ink=ink;
    unsigned x=0, len=0;
    while (*s) {
        const char *start=s;
        x+=advanceX(nextChar(&s));
        if (x>208 || len+(s-start)>=sizeof(a->text)) { s=start; break; }
        while (start<s) a->text[len++]=*start++;
    }
    // Keep a closing mark with its last character instead of orphaning it.
    if (*s && len) {
        const char *look=s;
        unsigned cp=nextChar(&look);
        if (cp==0x3002 || cp==0xff0c || cp==0xff01 || cp==0xff1f ||
            cp==0x3001 || cp==0x201d || cp==0x2026 || cp==0xff1b || cp==0x300d) {
            do { s--; len--; } while (len && (*s & 0xc0)==0x80);
        }
    }
    a->text[len]=0;
    return s;
}
static void rightLabel(unsigned row,const char *s) {
    unsigned n=0;
    while (*s && n<sizeof(layout[row].right)-1) layout[row].right[n++]=*s++;
    layout[row].right[n]=0;
}
static void label(unsigned row,unsigned style,unsigned ink,const char *s) {
    line(row,ink,s);
    layout[row].style=style;
}
static void panel(unsigned first,unsigned last,int selected) {
    for (unsigned i=first;i<=last;i++)
        layout[i].flags=BOX|(selected?FOCUS:0)|(i==first?TOP:0)|(i==last?BOTTOM:0);
}
static void bodyAt(const char *s,unsigned start,unsigned end,unsigned color) {
    for (unsigned i=start; i<=end && *s; i++) s=line(i,color,s);
    if (!*s) return;
    char *p=layout[end].text;
    unsigned x=0;
    const char *q=p;
    while (*q) {
        const char *prev=q;
        x+=advanceX(nextChar(&q));
        if (x>192) { q=prev; break; }
    }
    p+=(q-p);
    *p++=0xe2; *p++=0x80; *p++=0xa6; *p=0;
}
static char *digits(char *p,unsigned n) {
    if (n>=100) *p++='0'+n/100%10;
    if (n>=10) *p++='0'+n/10%10;
    *p++='0'+n%10; *p=0;
    return p;
}
static void counter(unsigned row,unsigned current,unsigned count) {
    char *p=digits(layout[row].right,current);
    *p++='/'; digits(p,count);
}
static void meter(unsigned row,const char *text,unsigned value) {
    label(row,METER,MUTED,text);
    layout[row].value=value;
    char *p=digits(layout[row].right,value);
    *p++='%'; *p=0;
}

// All drawing coordinates are local to one band. No display-sized framebuffer.
static void rect(int x,int y,int w,int h,uint16_t color) {
    for (int j=0;j<h;j++) {
        uint16_t *p=strip+(j+y)*WIDTH+x;
        for (int i=0;i<w;i++) *p++=color;
    }
}
static int draw(int x,int y,uint16_t ink,const char *s) {
    while (*s) {
        unsigned cp=nextChar(&s);
        int step=advanceX(cp);
        if (cp!=' ') {
            uint8_t mask[32];
            if (x622_resource_read("text.b1",7,32*glyph(cp),mask,sizeof(mask))!=sizeof(mask)) return -1;
            int left=x+(step-16)/2;
            for (int j=0;j<16;j++) {
                unsigned bits=mask[j*2]*256u+mask[j*2+1];
                for (int k=0;bits;k++,bits>>=1) {
                    int dx=left+15-k;
                    if ((bits&1) && (unsigned)dx<WIDTH) strip[(j+y)*WIDTH+dx]=ink;
                }
            }
        }
        x+=step;
    }
    return 0;
}
static int sameText(const char *a,const char *b) {
    while (*a && *a==*b) { a++; b++; }
    return *a==*b;
}
static int displayLine(unsigned row) {
    Line *a=layout+row,*b=shown+row;
    if (a->theme==b->theme && a->ink==b->ink && a->flags==b->flags &&
        a->style==b->style && a->value==b->value &&
        sameText(a->text,b->text) && sameText(a->right,b->right)) return 0;
    const uint16_t *c=palettes[a->theme];
    int h=rowY[row+1]-rowY[row], y=(h-16)/2, x=16, end=224;
    int active=a->flags&FOCUS;
    uint16_t ink=c[a->ink], accent=c[active?INK:EDGE];
    rect(0,0,WIDTH,h,c[BG]);
    if (a->flags&BOX) {
        int t=(a->flags&TOP)?2:0, base=h-((a->flags&BOTTOM)?2:0);
        rect(7,t,226,base-t,c[PANEL]);
        rect(6,t,1,base-t,accent);rect(233,t,1,base-t,accent);
        if (a->flags&TOP) {
            rect(6,t,228,1,accent);
            if (active) rect(6,t,32,2,accent);
            y+=2;
        }
        if (a->flags&BOTTOM) {
            rect(6,base-1,228,1,accent);
            y-=2;
        }
    }
    switch (a->style) {
    case BRAND: {
        // Two square eyes and a short aerial echo Buddy's double-ring bezel.
        rect(6,3,228,1,c[EDGE]); rect(6,25,228,1,c[EDGE]);
        rect(6,4,1,21,c[EDGE]); rect(233,4,1,21,c[EDGE]);
        x=41; end=198; y=6;
        rect(14,9,18,12,c[INK]);rect(16,11,14,7,c[BG]);
        rect(19,13,2,3,c[LIT]);rect(25,13,2,3,c[LIT]);
        rect(22,7,2,2,c[INK]);rect(21,6,4,1,c[INK]);
        rect(12,12,2,5,c[INK]);rect(32,12,2,5,c[INK]);
        for (int i=0;i<4;i++) rect(205+6*i,17-i*3,4,4+i*3,c[a->value?INK:TRACK]);
        break;
    }
    case UP_CARD: case DOWN_CARD:
        if (active) rect(15,y-1,19,18,c[INK]);
        if (draw(17,y,c[active?BG:MUTED],a->style==UP_CARD?"↑":"↓")<0) return -1;
        x=41;break;
    case METER:
        rect(56,y+5,120,7,c[TRACK]);
        rect(56,y+5,a->value*120/100,7,c[LIT]);
        break;
    case HEADING:
        rect(16,y+1,4,14,c[INK]);x=28;break;
    case CENTER: x=(WIDTH-textWidth(a->text))/2;break;
    case CODE:
        for (int i=0;i<6;i++) {
            int left=23+i*32+(i>=3?6:0);
            char d[]={a->text[i],0};
            rect(left,0,28,h,c[INK]);
            if (draw(left+10,y,c[BG],d)<0) return -1;
        }
        x=-1;break;
    case WAVE:
        for (int i=0;i<33;i++) {
            int height=a->right[i/2]-1;
            int size=2+height*(i%2?3:5);
            rect(22+i*6,(h-size)/2,3,size,c[height?INK:EDGE]);
        }
        break;
    }
    if (x>=0 && draw(x,y,ink,a->text)<0) return -1;
    if (a->style!=WAVE && *a->right && draw(end-textWidth(a->right),y,c[a->style==METER?LIT:MUTED],a->right)<0) return -1;
    if (x622_gfx_blit(0,rowY[row],WIDTH,h,strip,WIDTH*h*2)<0) return -1;
    *b=*a;
    return 1;
}
static int paint(int budget) {
    for (unsigned row=0;row<ROWS && budget;row++) {
        int result=displayLine(row);
        if (result<0) return -1;
        budget-=result;
    }
    return budget==0;
}
static int background(void) {
    x622_gfx_command_t fill={.opcode=X622_GFX_FILL_RECT,.w=240,.h=240,.color=palettes[theme][BG]};
    return x622_gfx_submit(&fill,sizeof(fill),0,0,240,240);
}
