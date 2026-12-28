"""Host-side SPI simulation. Run with Python 3 and gcc on PATH."""
import pathlib
import subprocess
import tempfile

main = pathlib.Path(__file__).resolve().parents[1] / "main"
src = (main / "main.c").read_text(encoding="utf8")
mock = r'''
#include "lcd_region.h"
#include "lcd_brightness.h"
#define network_brightness() 100
#include <assert.h>
#include <stdio.h>
typedef struct { int x1,y1,x2,y2; } lv_area_t;
typedef int esp_err_t;
enum { LCD_H_RES=240, LCD_DMA_ROWS=16, LCD_X_GAP=0, LCD_Y_GAP=0,
       ESP_OK=0, LCD_CMD_CASET=42, LCD_CMD_RASET=43, LCD_CMD_RAMWR=44,
       lcd_io=0, s_lcd_panel=0, pdTRUE=1 };
#define ESP_LOGW(...)
#define ESP_LOGE(...)
#define esp_timer_get_time() 0
#define network_rotation() 0
static int mirror=2, lights;
static int network_mirror(void) { return mirror; }
#define LCD_PIN_BL 3
#define xSemaphoreTake(a,b) complete()
static uint16_t pixels[57600], a[3840], b[3840], *s_lcd_dma=a,*s_lcd_alt;
static unsigned lcd_pending,lcd_errors,lcd_windows,lcd_pixels,lcd_last_us,lcd_frames;
static bool lcd_streaming,timeout;
static int pos,depth,peak,commands,fail_at=-1;
static int gpio_set_level(int pin,int level) {
    assert(pin==LCD_PIN_BL && level==1 && !depth && !lcd_pending && pos==57600);
    assert(++lights==1);
    return ESP_OK;
}
static struct { const uint16_t *ptr; int start,len; } q[2];
static int complete(void) {
    assert(depth>0);
    if (timeout) return 0;
    for(int i=0;i<q[0].len;i++) {
        int p=q[0].start+i;
        assert(q[0].ptr[i]==pixels[mirror ? (239-p/240)*240+p%240 : p]);
    }
    q[0]=q[1];
    depth--;
    return 1;
}
static int submit(const uint16_t *ptr,int n) {
    if(pos==fail_at) return -1;
    assert(depth<2 && (!depth || ptr!=q[0].ptr));
    q[depth].ptr=ptr;
    q[depth].start=pos;
    q[depth].len=n;
    pos+=n;
    depth++;
    if(depth>peak) peak=depth;
    return 0;
}
static int esp_lcd_panel_io_tx_param(int io,int cmd,const uint8_t *p,int n) {
    assert(!io && !depth && n==4 && !memcmp(p,(uint8_t[]){0,0,0,239},4));
    assert(cmd==42+commands);
    commands++;
    return 0;
}
static int esp_lcd_panel_io_tx_color(int io,int cmd,const uint16_t *ptr,int n) {
    assert(!io && commands==2 && cmd==(pos?-1:44));
    return submit(ptr,n/2);
}
static int esp_lcd_panel_draw_bitmap(int panel,int x,int y,int r,int end,const uint16_t *ptr) {
    assert(!panel && !depth && x==0 && r==240 && pos==240*y);
    return submit(ptr,240*(end-y));
}
'''
# Exercise the actual firmware implementation with deferred completion callbacks.
start = src.index("static bool lcd_drain(")
axis = src.index("static esp_err_t lcd_axis(", start)
impl = src[start:src.index("\n}", axis)+2]
impl += src[src.index("static int displayed_angle,"):src.index("static void display_pixels(")]
tests = r'''
int main(void) {
    for(int level=30;level<=200;level+=5) {
        lcd_gamma_set(&lcd_gamma,level);
        for(unsigned i=0;i<65536;i++) {
            uint16_t p=__builtin_bswap16(i);
            lcd_gamma_apply(&lcd_gamma,&p,1);
            unsigned v=__builtin_bswap16(p);
            if(level==100 || i==0 || i==65535) assert(v==i);
            for(int shift=0;shift<=11;shift+=shift==0?5:6) {
                unsigned mask=shift==5?63:31;
                unsigned src=(i>>shift)&mask, dst=(v>>shift)&mask;
                assert(level<100 ? dst<=src : dst>=src);
                if(!src || src==mask) assert(src==dst);
            }
        }
    }
    for(int i=0;i<57600;i++) pixels[i]=i;
    lv_area_t partial={0,0,7,7};
    fail_at=3840;
    assert(!lcd_present(pixels,&partial) && !lights);
    pos=0;
    fail_at=-1;
    assert(lcd_present(pixels,&partial) && lights==1 && displayed_mirror==2);
    mirror=0;
    for(int fast=0;fast<2;fast++) for(int dual=0;dual<2;dual++) {
        lcd_streaming=fast;
        s_lcd_alt=dual?b:NULL;
        pos=peak=commands=0;
        assert(lcd_present(pixels,NULL));
        assert(pos==57600 && !depth && !lcd_pending);
        assert(peak==1+(fast&&dual) && lcd_windows==(fast?1:15));
    }
    pos=commands=0;
    fail_at=3840;
    assert(!lcd_present(pixels,NULL) && !lcd_streaming && !depth);
    fail_at=-1;
    pos=0;
    timeout=true;
    assert(!lcd_present(pixels,NULL) && depth==1);
    assert(!lcd_present(pixels,NULL) && depth==1);
    timeout=false;
    pos=0;
    assert(lcd_present(pixels,NULL) && !depth && lcd_errors==4 && lcd_frames==6);
    puts("DMA queue, compatibility, error and timeout recovery passed");
}
'''
with tempfile.TemporaryDirectory() as temp:
    exe = pathlib.Path(temp) / "test.exe"
    subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-I", str(main), "-x", "c", "-", "-o", str(exe)],
                   input=mock + impl + tests, text=True, check=True)
    subprocess.run([str(exe)], check=True)
