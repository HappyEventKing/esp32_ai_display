/* Cartoon avatar for the 480x272 RGB panel. All drawing runs in the LVGL task. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl.h"
#include "esp_log.h"
#include "connectivity.h"

#define INK 0x263e59
#define WATER 0x40b9e6
#define ACCENT 0x68b8d1
#define WHITE 0xfffdf2
#define LENGTH(a) (sizeof(a) / sizeof((a)[0]))

typedef enum { FACE, EYES, MOUTH, NOSE, EAR } avatar_t;
typedef enum { NEUTRAL, JOY, LAUGHTER, AFFECTION, SHAME, RELIEF, SADNESS, TEARY, CRYING, SOBBING, WAILING, ANGER, CURIOSITY, SURPRISE, FEAR, DISGUST, CONFUSION, SLEEPINESS, LISTENING, THINKING, SPEAKING, MOOD_COUNT } mood_t;
static const char *const mood_names[] = {"neutral","joy","laughter","affection","shame","relief","sadness","teary","crying","sobbing","wailing","anger","curiosity","surprise","fear","disgust","confusion","sleepiness","listening","thinking","speaking"};
static const char *const style_names[] = {"ocean","amber","rose","mono"};
static const char *const layout_names[] = {"eyes","nose","eyes_nose","mouth","eyes_mouth","nose_mouth","face","ears","eyes_ears","nose_ears","eyes_nose_ears","mouth_ears","eyes_mouth_ears","nose_mouth_ears","full"};
static lv_obj_t *screen;
static int layout_index, style, current_mood = -1, state_mood = -1, expression_mood = -1, intensity = 75;
static uint32_t started, expression_start, last_touch;
static int touch_x, touch_y;
static bool touching;

static avatar_t avatar_for_layout(int index)
{
    switch (index) { case 0: return EYES; case 1: return NOSE; case 3: return MOUTH; case 7: return EAR; default: return FACE; }
}
static int mood_from_name(const char *name)
{
    static const struct { const char *name; mood_t mood; } aliases[] = {
        {"happy",JOY},{"excited",LAUGHTER},{"love",AFFECTION},{"sad",SADNESS},
        {"angry",ANGER},{"curious",CURIOSITY},{"surprised",SURPRISE},
        {"sleepy",SLEEPINESS},{"confused",CONFUSION}
    };
    for (size_t i=0; i<LENGTH(mood_names); i++) if (!strcmp(name,mood_names[i])) return i;
    for (size_t i=0; i<LENGTH(aliases); i++) if (!strcmp(name,aliases[i].name)) return aliases[i].mood;
    return -1;
}
static bool crying(mood_t m) { return m >= TEARY && m <= WAILING; }
static uint32_t background_color(mood_t m)
{
    if (m == ANGER) return 0xf5c9b5;
    if (m == SURPRISE) return 0xf7e8ae;
    if (m == SADNESS || crying(m) || m == FEAR || m == SLEEPINESS) return 0xc5d6ef;
    if (m == CURIOSITY || m == RELIEF) return 0xc6e9df;
    static const uint32_t colors[] = {0xbfe3ed,0xf7e4b6,0xf3d4db,0xd7e0e6};
    return colors[style & 3];
}
static void rect(lv_layer_t *l, int x,int y,int w,int h,int radius,uint32_t color)
{
    if (w <= 0 || h <= 0) return;
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d); d.bg_color=lv_color_hex(color); d.bg_opa=LV_OPA_COVER; d.radius=radius;
    lv_area_t a={x,y,x+w-1,y+h-1}; lv_draw_rect(l,&d,&a);
}
static void oval(lv_layer_t *l,int x,int y,int w,int h,uint32_t color) { rect(l,x-w/2,y-h/2,w,h,LV_RADIUS_CIRCLE,color); }
static void line(lv_layer_t *l,int x1,int y1,int x2,int y2,int width,uint32_t color)
{
    lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d); d.p1.x=x1;d.p1.y=y1;d.p2.x=x2;d.p2.y=y2;d.width=width;d.round_start=1;d.round_end=1;d.color=lv_color_hex(color);lv_draw_line(l,&d);
}
static void arc(lv_layer_t *l,int x,int y,int radius,int width,int a,int b,uint32_t color)
{
    lv_draw_arc_dsc_t d;lv_draw_arc_dsc_init(&d);d.center.x=x;d.center.y=y;d.radius=radius;d.width=width;d.start_angle=a;d.end_angle=b;d.rounded=1;d.color=lv_color_hex(color);lv_draw_arc(l,&d);
}
static void draw_eyes(lv_layer_t *l,mood_t m,int k,float t,int dx,int dy,bool large)
{
    int gap=large?108:112, cy=large?125:103, w=large?70:66, h=large?102:90;
    bool asleep=m==SLEEPINESS, happy=m==JOY||m==LAUGHTER||m==RELIEF, squeezed=m==SOBBING||m==WAILING;
    for(int i=0;i<2;i++){
        int side=i?1:-1, x=240+side*gap+dx, y=cy+dy;
        int shake=(m==FEAR)?(int)(4*k*sinf(t*18+i)/100):squeezed?(int)(3*k*sinf(t*12+i)/100):0;x+=shake;
        if(happy||asleep||squeezed){
            int radius=large?42:39;
            if(asleep) arc(l,x,y-14,radius,11,45,135,INK);
            else if(squeezed){line(l,x-34,y-12,x+32,y+5,10,INK);line(l,x-34,y+16,x+32,y+5,10,INK);}
            else arc(l,x,y+22,radius,11,220,320,INK);
        } else {
            int eh=h;
            if(m==ANGER||m==DISGUST) eh=h*65/100;
            if(m==SURPRISE||m==FEAR) eh=h*110/100;
            if(m==CONFUSION&&i==0) eh=h*70/100;
            oval(l,x,y,w,eh,INK);
            if(m==FEAR){oval(l,x,y,20,25,WHITE);oval(l,x+(int)(3*sinf(t*7)),y,8,12,INK);}
            else {
                int gx=0,gy=0;
                if(touching || lv_tick_elaps(last_touch)<1200){gx=(touch_x-240)/35;gy=(touch_y-136)/45;}
                else if(m==CURIOSITY||m==CONFUSION||m==THINKING)gx=(int)(7*sinf(t*2));
                oval(l,x-10+gx,y-17+gy,14,18,WHITE);oval(l,x+12+gx,y+16+gy,6,7,WHITE);
            }
            if(m==TEARY) oval(l,x,y+eh/2-9,w-8,10,WATER);
        }
        if(m==CRYING||m==SOBBING){int fall=((int)(t*45)+i*28)%55;oval(l,x+side*30,y+48+fall,10+k/20,15+k/15,WATER);}
        if(m==WAILING){line(l,x+side*31,y+13,x+side*34,272,10+k/8,WATER);}
        if(m==SADNESS||m==TEARY||m==CRYING||m==FEAR)line(l,x-25,y-h/2-10,x+25,y-h/2-14,5,INK);
        if(m==ANGER)line(l,x-30,y-h/2-3+(i?10:0),x+30,y-h/2-3+(i?0:10),7,INK);
    }
}
static void draw_mouth(lv_layer_t *l,mood_t m,int k,float t,int cx,int cy,bool large)
{
    int w=large?170:68, h=large?80:35;
    bool smile=m==JOY||m==LAUGHTER||m==AFFECTION||m==SPEAKING;
    bool open=m==LAUGHTER||m==SURPRISE||m==FEAR||m==SLEEPINESS||m==SOBBING||m==WAILING||m==SPEAKING;
    if(open){
        if(m==SURPRISE||m==SLEEPINESS||m==FEAR||m==SOBBING)w=w*2/3;
        float pulse=(m==LAUGHTER||m==SOBBING||m==WAILING||m==SPEAKING)?(1.0f+0.28f*sinf(t*8)):1;
        h=(int)(h*pulse);oval(l,cx,cy,w,h,INK);
        if(m==LAUGHTER||m==WAILING||m==SPEAKING)oval(l,cx,cy+h/4,w/2,h/4,ACCENT);
    } else if(m==SADNESS||m==TEARY||m==CRYING){arc(l,cx,cy+25,large?65:32,large?10:6,225,315,INK);}
    else if(m==ANGER||m==DISGUST)line(l,cx-w/3,cy,cx+w/3,cy-3,large?10:6,INK);
    else if(smile){arc(l,cx,cy-20,large?70:33,large?10:6,35,145,INK);}
    else line(l,cx-w/3,cy,cx+w/3,cy,large?10:6,INK);
}
static void draw_avatar(lv_event_t *event)
{
    lv_layer_t *l=lv_event_get_layer(event);mood_t m=touching?SURPRISE:(current_mood<0?NEUTRAL:current_mood);
    avatar_t a=avatar_for_layout(layout_index);float t=lv_tick_elaps(started)/1000.0f;int k=intensity;
    int dx=0,dy=0;
    if(m==JOY||m==LAUGHTER)dy=-(int)(9*k*fabsf(sinf(t*4))/100);
    else if(m==SLEEPINESS||m==RELIEF||m==NEUTRAL)dy=(int)(7*k*sinf(t*1.7f)/100);
    else if(m==CURIOSITY||m==CONFUSION)dx=(int)(10*k*sinf(t*2)/100);
    else if(m==FEAR||m==WAILING||m==SOBBING)dx=(int)(5*k*sinf(t*13)/100);
    if(a==FACE||a==EYES)draw_eyes(l,m,k,t,dx,dy,a==EYES);
    if(a==FACE){
        oval(l,47+dx,176+dy,51,17,0x8cc8d7);oval(l,433+dx,176+dy,51,17,0x8cc8d7);
        oval(l,240+dx,161+dy,17,11,0x438ca5);
        draw_mouth(l,m,k,t,240+dx,211+dy,false);
    } else if(a==MOUTH)draw_mouth(l,m,k,t,240+dx,137+dy,true);
    else if(a==NOSE){
        int w=148+(int)(12*k*sinf(t*3)/100),h=100-(int)(9*k*sinf(t*3)/100);
        oval(l,240+dx,135+dy,w,h,INK);oval(l,212+dx,119+dy,25,12,WHITE);
        if(m==CURIOSITY||m==SOBBING||m==WAILING)for(int i=-1;i<=1;i+=2)arc(l,240+i*112,135+dy,18,5,i<0?120:300,i<0?240:60,ACCENT);
    }else if(a==EAR){
        int tip=240+(int)(35*k*sinf(t*2.7f)/100);
        if(m==SADNESS||crying(m)||m==SLEEPINESS)tip+=55;
        line(l,240+dx,219+dy,tip+dx,57+dy,62,INK);line(l,240+dx,207+dy,tip+dx,66+dy,28,ACCENT);
    }
    if(m==SLEEPINESS){int y=64-((int)(t*15)%22);line(l,410,y,430,y,4,INK);line(l,430,y,410,y+17,4,INK);line(l,410,y+17,430,y+17,4,INK);}
}
static void tick(lv_timer_t *timer)
{
    (void)timer;char command[24],value[48];
    while(connectivity_next_command(command,sizeof(command),value,sizeof(value))){
        if(!strcmp(command,"expression")){
            int next=mood_from_name(value);
            if(next>=0){expression_mood=next;expression_start=lv_tick_get();connectivity_publish_display_state(NULL,NULL,NULL,mood_names[next]);}
            else if(!strcmp(value,"clear")){expression_mood=-1;connectivity_publish_display_state(NULL,NULL,NULL,"clear");}
        }else if(!strcmp(command,"intensity")){
            char *end;long n=strtol(value,&end,10);if(*value&&!*end&&n>=0&&n<=100){intensity=(int)n;connectivity_publish_intensity(intensity);}
        }else if(!strcmp(command,"state")){
            int next=!strcmp(value,"auto")?-1:!strcmp(value,"idle")?NEUTRAL:!strcmp(value,"listening")?LISTENING:!strcmp(value,"thinking")?THINKING:!strcmp(value,"speaking")?SPEAKING:-2;
            if(next!=-2){state_mood=next;connectivity_publish_display_state(NULL,NULL,value,NULL);}
        }else if(!strcmp(command,"style")){
            for(int i=0;i<LENGTH(style_names);i++)if(!strcmp(value,style_names[i])){style=i;connectivity_publish_display_state(style_names[i],NULL,NULL,NULL);break;}
        }else if(!strcmp(command,"layout")){
            for(int i=0;i<LENGTH(layout_names);i++)if(!strcmp(value,layout_names[i])){layout_index=i;connectivity_publish_display_state(NULL,layout_names[i],NULL,NULL);break;}
        }
    }
    if(expression_mood>=0&&lv_tick_elaps(expression_start)>=4200){expression_mood=-1;connectivity_publish_display_state(NULL,NULL,NULL,"clear");}
    static const mood_t automatic[]={CURIOSITY,JOY,NEUTRAL,SLEEPINESS,NEUTRAL};
    int mood=expression_mood>=0?expression_mood:state_mood>=0?state_mood:automatic[(lv_tick_elaps(started)/7000)%LENGTH(automatic)];
    if(mood!=current_mood){current_mood=mood;ESP_LOGI("avatar","Expression: %s",mood_names[mood]);}
    lv_obj_set_style_bg_color(screen,lv_color_hex(background_color(mood)),0);
    lv_obj_invalidate(screen);
}
void example_lvgl_demo_ui(lv_display_t *disp)
{
    style=connectivity_default_style()&3;const char *configured=connectivity_default_layout();
    for(int i=0;i<LENGTH(layout_names);i++)if(!strcmp(configured,layout_names[i]))layout_index=i;
    screen=lv_display_get_screen_active(disp);lv_obj_remove_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(screen,LV_OPA_COVER,0);lv_obj_add_event_cb(screen,draw_avatar,LV_EVENT_DRAW_MAIN_END,NULL);
    started=lv_tick_get();tick(NULL);lv_timer_create(tick,16,NULL);
}
void example_touch_update(bool pressed,int x,int y,const char *status)
{
    (void)status;touching=pressed;if(pressed){touch_x=x;touch_y=y;last_touch=lv_tick_get();}
}
