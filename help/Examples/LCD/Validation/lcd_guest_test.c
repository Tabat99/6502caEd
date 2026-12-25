#include "cpu.h"
#include "via.h"
#include "lcd.h"
#include "simprofile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"CASE %u @ %u Hz: check failed line %d: %s\n",m->which,m->hz,__LINE__,#x);exit(1);} } while(0)
typedef struct {
    uint8_t mem[65536]; via_t via; lcd_t lcd;
    unsigned which,hz,width,base,cols,rows,dbits[8],rs,rw,e,ctrl_a;
    int old_e; bool force_busy; unsigned stage, reads, status_reads, busy_seen, writes, edges;
    uint64_t last_rise,last_fall;
    char console[128]; size_t console_n;
} machine;
static unsigned pins(machine *m,unsigned a){
    return a ? (via_get_pa_out(&m->via)|(m->via.PA_in & ~m->via.DDRA))
             : (via_get_pb_out(&m->via)|(m->via.PB_in & ~m->via.DDRB));
}
static void line(machine *m,int row,const char *expect){
    for(size_t i=0;i<strlen(expect);i++){
        unsigned b=lcd_get_char(&m->lcd,i,row);
        if(b!=(unsigned char)expect[i]){
            fprintf(stderr,"case %u row %d col %zu got %02x expected %02x\n",m->which,row,i,b,(unsigned char)expect[i]);
            exit(1);
        }
    }
}
static void stage_check(machine *m,unsigned stage) {
    CHECK(m->lcd.warning_sequence==0);
    if(m->which==3) {
        if(stage==1) {
            CHECK(!m->lcd.font_5x10&&m->lcd.two_line);
            line(m,0,"5x8 CUSTOM: ");line(m,1,"PRESS KEY");
            CHECK(lcd_get_char(&m->lcd,12,0)==0 && m->lcd.cgram[4]==31);
        }
        if(stage==2) {
            CHECK(m->lcd.font_5x10&&!m->lcd.two_line);
            for(int i=0;i<4;i++){
                const unsigned code[]={0,1,8,9};
                CHECK(lcd_get_char(&m->lcd,i,0)==code[i]);
                uint8_t glyph[11];lcd_get_glyph(&m->lcd,code[i],glyph);
                CHECK(glyph[9]==17&&glyph[5]==31);
            }
            CHECK(lcd_get_char(&m->lcd,0,1)==' ');
        }
    }
    if(m->which==5){
        if(stage==1){line(m,0,"0123456789ABCDEF");line(m,1,"abcdefghijklmnop");}
        if(stage==2){CHECK(m->lcd.shift_offset==2);line(m,0,"23456789ABCDEF");}
        if(stage==3){CHECK(m->lcd.shift_offset==0&&m->lcd.ac==3&&m->lcd.cursor_on&&m->lcd.blink_on);}
    }
}
static uint8_t rd(uint32_t addr,void *ctx) {
    machine *m=ctx;
    if(addr==0x9031) return 'K';
    if(addr>=m->base&&addr<m->base+16) return via_read(&m->via,addr&15);
    return m->mem[addr&65535];
}
static void wr(uint32_t addr,uint8_t val,void *ctx){
    machine *m=ctx;
    if(addr==0x9030){
        if(m->console_n+1<sizeof m->console)m->console[m->console_n++]=val;
        return;
    }
    if(addr<m->base||addr>=m->base+16){
        m->mem[addr&65535]=val;
        if(addr==0x0f01&&val){m->stage=val;stage_check(m,val);}
        return;
    }
    via_write(&m->via,addr&15,val);
    unsigned c=pins(m,m->ctrl_a);
    int e=!!(c&(1<<m->e)),rs=!!(c&(1<<m->rs)),rw=!!(c&(1<<m->rw));
    if(!m->old_e&&e){
        if(m->edges) CHECK(m->lcd.cpu_cycles-m->last_fall>=8);
        m->last_rise=m->lcd.cpu_cycles;
        if(rw){
            unsigned v=lcd_read_pins(&m->lcd,rs,m->width);
            if(!rs && (m->width==8 || !m->lcd.nibble_pending)){
                unsigned busy_mask=m->width==8?0x80:0x08;
                if(m->force_busy) v|=busy_mask;
                m->status_reads++;
                if(v&busy_mask) m->busy_seen++;
            }
            uint8_t in=m->via.PA_in;
            for(unsigned i=0;i<m->width;i++){
                unsigned mask=1<<m->dbits[i];
                CHECK(!(m->via.DDRA & mask));
                in=(in&~mask)|((v&(1<<i))?mask:0);
            }
            via_set_pa(&m->via,in);
        }
    }
    if(m->old_e&&!e){
        CHECK(m->lcd.cpu_cycles-m->last_rise>=8);
        unsigned v=0;
        if(!rw){
            unsigned data=pins(m,1);
            for(unsigned i=0;i<m->width;i++){
                unsigned mask=1<<m->dbits[i];
                CHECK(m->via.DDRA & mask);
                if(data&mask)v|=1<<i;
            }
            m->writes++;
        }else m->reads++;
        lcd_strobe(&m->lcd,rs,rw,v,NULL);
        if(m->lcd.warning_sequence){
            fprintf(stderr,"LCD warning: %s at %llu, transfer %02x rs=%d rw=%d\n",lcd_warning_message(m->lcd.warning),(unsigned long long)m->lcd.cpu_cycles,v,rs,rw);
            exit(1);
        }
        m->last_fall=m->lcd.cpu_cycles;m->edges++;
    }
    m->old_e=e;
}
static void run(const char *file,unsigned which,unsigned hz,bool force_busy){
    machine *m=calloc(1,sizeof *m); if(!m)exit(1);
    m->which=which;m->hz=hz;m->force_busy=force_busy;m->width=which==2||which==3||which==7?8:4;
    m->cols=which==2||which==7?20:16; m->rows=which==2||which==7?4:which==4?1:2;
    m->base=which==4?0x9010:0x9000;
    for(unsigned i=0;i<m->width;i++)m->dbits[i]=i+(m->width==4?4:0);
    m->rs=0;m->rw=1;m->e=2;
    if(which==4){unsigned special[]={6,0,4,2};memcpy(m->dbits,special,sizeof special);m->ctrl_a=1;m->rs=1;m->rw=3;m->e=5;}
    FILE *f=fopen(file,"rb");CHECK(f);CHECK(fread(m->mem,1,65536,f)==65536);fclose(f);
    via_init(&m->via,NULL,NULL);
    lcd_init(&m->lcd,m->cols,m->rows,hz);m->lcd.is_4bit_iface=m->width==4;lcd_set_strict(&m->lcd,true);
    cpu_state_t cpu;cpu_init(&cpu,which==2||which==3||which==7?CPU_65C02:which==5?CPU_65816:CPU_6502);
    cpu_reset(&cpu,rd,m);
    unsigned n=0;
    for(;n<2000000&&!m->mem[0x0F00];n++){
        int cycles=cpu_step(&cpu,rd,wr,m);CHECK(cycles>0&&!cpu.unsupported&&!cpu.stopped);
        while(cycles--){via_tick(&m->via);lcd_tick(&m->lcd);}
    }
    if(force_busy){
        CHECK(m->mem[0x0F00]==0xFF && m->mem[0x0F02]==1);
        CHECK(m->reads==(m->width==8?4096:8192) && !m->lcd.nibble_pending && !m->old_e);
        CHECK(m->status_reads==4096 && m->busy_seen==4096);
        CHECK(!(pins(m,m->ctrl_a)&(1<<m->rw)));
        for(unsigned i=0;i<m->width;i++) CHECK(m->via.DDRA&(1<<m->dbits[i]));
        CHECK(!m->lcd.warning_sequence);
        printf("PASS: %u-bit stuck-busy timeout at %u Hz, 4096 complete status reads; bus restored\n",m->width,hz);
        free(m);return;
    }
    if(m->mem[0x0F00]!=1){
        fprintf(stderr,"guest result=%02x err=%02x PC=%04x A=%02x SP=%04x, RS/RW/E=%02x, AC=%02x, console=%s\n",m->mem[0xf00],m->mem[0xf02],(unsigned)cpu.PC,(unsigned)cpu.A,(unsigned)cpu.SP,pins(m,m->ctrl_a),m->lcd.ac,m->console);
    }
    CHECK(m->mem[0x0F00]==1);
    CHECK(m->lcd.initialised&&m->lcd.display_on&&m->lcd.bus_8bit==(m->width==8)&&!m->lcd.nibble_pending);
    CHECK(m->lcd.warning_sequence==0 && !m->old_e);
    CHECK((pins(m,m->ctrl_a)&(1<<m->rw))==0);
    for(unsigned i=0;i<m->width;i++)CHECK(m->via.DDRA&(1<<m->dbits[i]));
    if(which==1){line(m,0,"HELLO 6502");line(m,1,"LCD 4-BIT READY");CHECK((m->via.DDRA&1)&&(m->via.ORA&1)&&(m->via.DDRB&128)&&(m->via.ORB&128));}
    if(which==2){line(m,0,"ROW ONE");line(m,1,"ROW TWO");line(m,2,"ROW THREE");line(m,3,"ROW FOUR");}
    if(which==3){CHECK(m->stage==2);line(m,0,"BACK TO 5x8");line(m,1,"TWO LINES");CHECK(m->lcd.two_line&&!m->lcd.font_5x10);}
    if(which==4){line(m,0,"ABCDEFGHIJKLMNOP");CHECK(m->via.DDRA&128);CHECK(m->via.ORA&128);}
    if(which==5){CHECK(m->stage==3);line(m,0,"SCROLL PASS");CHECK(m->lcd.shift_offset==0&&!m->lcd.cursor_on&&!m->lcd.blink_on);}
    if(which==6){line(m,0,"REINIT PASS");line(m,1,"4-BIT READY");CHECK(m->lcd.two_line&&!m->lcd.font_5x10&&m->lcd.shift_offset==0);}
    if(which==7){
        line(m,0,"WRITE ONLY");line(m,1,"TIMED DELAYS");line(m,2,"R/W HELD LOW");line(m,3,"8-BIT READY");
        CHECK(m->reads==0&&m->status_reads==0&&m->busy_seen==0);
    } else {
        CHECK(m->status_reads>0 && m->busy_seen>0);
    }
    printf("PASS case %u @ %u Hz: %u LCD strobes (%u read, %u write), %u complete status reads begun, %u busy; no LCD timing warnings\n",
           which,hz,m->edges,m->reads,m->writes,m->status_reads,m->busy_seen);
    free(m);
}
static void profile_issue(void *ud,unsigned line,const char *source,const char *message) {
    (void)ud;(void)source;fprintf(stderr,"Profile issue at line %u: %s\n",line,message);
}
static void check_profile(const char *dir,unsigned i){
    const char *names[]={"lcd_01_4bit_text.asm","lcd_02_8bit_20x4.asm",
        "lcd_03_font_switch.asm","lcd_04_via2_split.asm","lcd_05_scroll_cursor.asm","lcd_06_reinit_errors.asm","lcd_07_write_only.asm"};
    machine state={0};machine *m=&state;m->which=i;
    char path[4096],text[65536];
    int len=snprintf(path,sizeof path,"%s/%s",dir,names[i-1]);CHECK(len>0&&(size_t)len<sizeof path);
    FILE *f=fopen(path,"rb");CHECK(f);
    size_t size=fread(text,1,sizeof text-1,f);CHECK(!ferror(f)&&feof(f));fclose(f);text[size]=0;
    simprofile_t base,profile;simprofile_defaults(&base);
    CHECK(simprofile_import_comments(&base,&profile,text,path,profile_issue,NULL)==PROFILE_IMPORT_OK);
    bool shared=i==4;
    int via=shared?2:1;
    const lcd_cfg_t *l=&profile.lcd;
    CHECK(profile.speed_hz==2000000 && l->enabled && l->strict && !profile.sd.enabled && !profile.acia.enabled);
    CHECK(profile.via1.enabled==!shared && profile.via2.enabled==shared);
    CHECK(profile.simio_tx.enabled&&profile.simio_tx.addr==0x9030&&profile.simio_rx.enabled&&profile.simio_rx.addr==0x9031);
    CHECK(l->bus_width==(i==2||i==3||i==7?8:4)&&l->cols==(i==2||i==7?20:16)&&l->rows==(i==2||i==7?4:i==4?1:2));
    CHECK(l->rs.via==via&&l->rw.via==via&&l->e.via==via);
    CHECK(l->rs.port==!shared&&l->rw.port==!shared&&l->e.port==!shared);
    CHECK(l->rs.bit==(shared?1:0)&&l->rw.bit==(shared?3:1)&&l->e.bit==(shared?5:2));
    int special[]={6,0,4,2};
    for(int k=0;k<l->bus_width;k++){
        CHECK(l->data[k].via==via && l->data[k].port==0 &&
              l->data[k].bit==(shared?special[k]:(k+(l->bus_width==4?4:0))));
    }
    printf("PASS: comment-profile %s\n",names[i-1]);
}
int main(int argc,char **argv){
    if(argc!=9)return 2;
    for(unsigned i=1;i<=7;i++){
        check_profile(argv[1],i);
        for(unsigned hz=2000000;hz<=16000000;hz*=8)run(argv[i+1],i,hz,false);
    }
    run(argv[7],6,2000000,true);
    run(argv[7],6,16000000,true);
    run(argv[3],2,2000000,true);
    run(argv[3],2,16000000,true);
    return 0;
}
