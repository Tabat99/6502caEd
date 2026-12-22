/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 MJD
 * End-to-end tests at the SD SPI pins; uses disposable files only.
 */
#ifndef _WIN32
#define _FILE_OFFSET_BITS 64
#endif
#include "sd.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
static sd_t card;
static bool selected;
static unsigned checks;
static bool bad_command_crc;
static uint8_t expected[1024*1024];
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
/* Two CPU cycles per pin phase: 2 MHz / 6 = 333 kHz SPI, below
 * the strict 400 kHz initialization limit. */
static void pins(bool clk,bool mosi){sd_update(&card,!selected,clk,mosi);sd_tick(&card);sd_tick(&card);}
static uint8_t exchange(uint8_t b){
 uint8_t got=0;
 for(int i=7;i>=0;i--){pins(false,(b>>i)&1);int bit=sd_update(&card,!selected,true,(b>>i)&1);sd_tick(&card);sd_tick(&card);got=(uint8_t)((got<<1)|bit);pins(false,(b>>i)&1);}
 return got;
}
static void deselect(void){selected=false;pins(false,true);exchange(255);}
static uint8_t crc7_frame(const uint8_t *p){
 unsigned crc=0;
 for(int i=0;i<5;i++)for(int j=7;j>=0;j--){unsigned feedback=((crc>>6)^((p[i]>>j)&1))&1;crc=(crc<<1)&127;if(feedback)crc^=9;}
 return (uint8_t)((crc<<1)|1);
}
static uint16_t crc16_data(const uint8_t *p,unsigned n){
 uint16_t c=0;
 for(unsigned i=0;i<n;i++){c^=(uint16_t)p[i]<<8;for(int j=0;j<8;j++)c=(uint16_t)((c<<1)^((c&0x8000)?0x1021:0));}return c;
}
static uint8_t command_selected(unsigned cmd,uint32_t arg){
 uint8_t frame[6]={(uint8_t)(0x40|cmd),(uint8_t)(arg>>24),(uint8_t)(arg>>16),(uint8_t)(arg>>8),(uint8_t)arg,0};frame[5]=crc7_frame(frame);if(bad_command_crc){frame[5]^=2;bad_command_crc=false;}
 for(int i=0;i<6;i++)exchange(frame[i]);
 for(int i=0;i<16;i++){uint8_t b=exchange(255);if(!(b&128))return b;}
 return 255;
}
static uint8_t command(unsigned cmd,uint32_t arg){deselect();selected=true;pins(false,true);return command_selected(cmd,arg);}
static void expect_token(uint8_t token){for(int i=0;i<64;i++){uint8_t b=exchange(255);if(b!=255){CHECK(b==token);return;}}CHECK(!"data token timeout");}
static void receive_data(unsigned addr,unsigned len){
 expect_token(0xfe);uint8_t b[512];for(unsigned i=0;i<len;i++)b[i]=exchange(255);
 uint16_t crc=(uint16_t)exchange(255)<<8;crc|=exchange(255);
 CHECK(!memcmp(b,expected+addr,len));CHECK(crc==crc16_data(b,len));
}
static void wait_ready(void){for(int i=0;i<10000;i++)if(exchange(255)==255)return;CHECK(!"busy timeout");}
static void transmit_data(unsigned addr,unsigned len,uint8_t token,bool bad_crc){
 uint8_t b[512];for(unsigned i=0;i<len;i++)b[i]=(uint8_t)(i*7+addr+checks);
 exchange(token);for(unsigned i=0;i<len;i++)exchange(b[i]);
 uint16_t crc=crc16_data(b,len);if(bad_crc)crc^=1;
 exchange((uint8_t)(crc>>8));exchange((uint8_t)crc);
 uint8_t response=255;for(int i=0;i<32&&response==255;i++)response=exchange(255);
 CHECK((response&31)==(bad_crc?SD_DATA_CRC_ERR:SD_DATA_ACCEPTED));
 if(!bad_crc)memcpy(expected+addr,b,len);
 wait_ready();
}
static void receive_register(uint8_t *data,unsigned len){
 expect_token(0xfe);for(unsigned i=0;i<len;i++)data[i]=exchange(255);
 uint16_t crc=(uint16_t)exchange(255)<<8;crc|=exchange(255);
 CHECK(crc==crc16_data(data,len));
}
static uint8_t application_command(unsigned cmd,uint32_t arg){
 CHECK(command(55,0)==0);deselect();return command(cmd,arg);
}
static void initialise(bool hc,const char *path){
 sd_init(&card,2000000,true);card.enabled=true;card.card_mode=hc?2:1;
 CHECK(sd_open(&card,path));selected=false;
 CHECK(command(0,0)==(SD_R1_IDLE|SD_R1_PARAM_ERR));deselect();
 for(int i=0;i<10;i++)exchange(255);
 bad_command_crc=true;CHECK(command(0,0)==(SD_R1_IDLE|SD_R1_CRC_ERR));deselect();
 CHECK(command(17,0)==SD_R1_IDLE);deselect();
 CHECK(command(0,0)==1);deselect();CHECK(command(8,0x1aa)==1);
 CHECK(exchange(255)==0);CHECK(exchange(255)==0);CHECK(exchange(255)==1);CHECK(exchange(255)==0xaa);deselect();
 if(hc){CHECK(command(55,0)==1);deselect();CHECK(command(41,0)==1);deselect();}
 CHECK(command(55,0)==1);deselect();CHECK(command(41,0x40000000)==0);deselect();
 CHECK(command(59,1)==0);deselect();
 CHECK(command(58,0)==0);CHECK(exchange(255)==(hc?0xc0:0x80));for(int i=0;i<3;i++)exchange(255);deselect();
}
static uint64_t csd_capacity(void){
 CHECK(command(9,0)==0);expect_token(0xfe);uint8_t c[16];for(int i=0;i<16;i++)c[i]=exchange(255);
 uint16_t crc=(uint16_t)exchange(255)<<8;crc|=exchange(255);CHECK(crc==crc16_data(c,16));deselect();
 if(card.is_sdhc)return (((((uint64_t)c[7]&63)<<16)|((uint64_t)c[8]<<8)|c[9])+1ULL)<<19;
 CHECK((c[6]&0xe0)==0xe0);CHECK(c[13]&0x20);
 unsigned size=((c[6]&3)<<10)|(c[7]<<2)|(c[8]>>6);unsigned mult=((c[9]&3)<<1)|(c[10]>>7);
 return (uint64_t)(size+1) << (mult+2+(c[5]&15));
}
static void test_card(bool hc,const char *path){
 for(unsigned i=0;i<sizeof expected;i++)expected[i]=(uint8_t)(i*17+(i>>8));
 FILE *f=fopen(path,"wb");CHECK(f);CHECK(fwrite(expected,1,sizeof expected,f)==sizeof expected);CHECK(fclose(f)==0);
 initialise(hc,path);CHECK(csd_capacity()==sizeof expected);
 unsigned lengths[]={1,2,3,16,128,256,511,512};
 for(unsigned k=0;k<sizeof lengths/sizeof lengths[0];k++){
  unsigned setting=lengths[k],len=hc?512:setting,addr=hc?512:511;
  CHECK(command(16,setting)==0);deselect();
  CHECK(command(17,hc?1:addr)==0);receive_data(addr,len);deselect();
  CHECK(command(24,hc?1:addr)==0);transmit_data(addr,len,0xfe,false);deselect();
  CHECK(command(17,hc?1:addr)==0);receive_data(addr,len);deselect();
  CHECK(command(24,hc?1:addr)==0);transmit_data(addr,len,0xfe,true);deselect();
  CHECK(command(17,hc?1:addr)==0);receive_data(addr,len);deselect();
 }
 CHECK(command(16,0)==SD_R1_PARAM_ERR);deselect();CHECK(command(16,513)==SD_R1_PARAM_ERR);deselect();
 unsigned len=hc?512:256;CHECK(command(16,256)==0);deselect();
 unsigned tail=sizeof expected-len;
 CHECK(command(17,hc?tail/512:tail)==0);receive_data(tail,len);deselect();
 CHECK(command(17,hc?sizeof expected/512:tail+1)==SD_R1_ADDR_ERR);deselect();
 CHECK(command(24,hc?sizeof expected/512:tail+1)==SD_R1_ADDR_ERR);deselect();
 CHECK(command(18,hc?tail/512:tail)==0);receive_data(tail,len);CHECK(exchange(255)==0x08);
 CHECK(command_selected(12,0)==0);deselect();
 CHECK(command(25,hc?4:2048)==0);
 transmit_data(2048,len,0xfc,false);transmit_data(2048+len,len,0xfc,false);
 exchange(0xfd);wait_ready();deselect();
 CHECK(command(18,hc?4:2048)==0);receive_data(2048,len);receive_data(2048+len,len);
 CHECK(command_selected(12,0)==0);deselect();
 CHECK(command(17,hc?4:2048)==0);receive_data(2048,len);deselect();
 // Status and register commands.
 uint8_t data[64];
 CHECK(command(10,0)==0);receive_register(data,16);CHECK(!memcmp(data+3,"65SIM",5));deselect();
 CHECK(application_command(51,0)==0);receive_register(data,8);CHECK(data[0]==2);deselect();
 CHECK(application_command(13,0)==0);CHECK(exchange(255)==0);receive_register(data,64);deselect();
 CHECK(application_command(22,0)==0);receive_register(data,4);CHECK(data[0]==0&&data[1]==0&&data[2]==0&&data[3]==2);deselect();
 CHECK(application_command(23,4)==0);deselect();
 // A rejected command must leave the active transfer length unchanged.
 bad_command_crc=true;CHECK(command(16,123)==SD_R1_CRC_ERR);deselect();CHECK(card.block_len==256);
 CHECK(command(59,0)==0);deselect();
 bad_command_crc=true;CHECK(command(16,123)==0);deselect();
 bad_command_crc=true;CHECK(command(8,0x1aa)==SD_R1_CRC_ERR);deselect();
 CHECK(command(59,1)==0);deselect();CHECK(command(16,256)==0);deselect();
 // Abort incomplete transfers without writing data or poisoning the next command.
 CHECK(command(17,hc?4:2048)==0);expect_token(0xfe);for(int i=0;i<7;i++)exchange(255);deselect();
 CHECK(command(24,hc?4:2048)==0);exchange(0xfe);for(int i=0;i<7;i++)exchange(0x42);deselect();
 CHECK(command(17,hc?4:2048)==0);receive_data(2048,len);deselect();
 // CRC checking remains enabled when strict timing is disabled.
 card.strict=false;
 CHECK(command(24,hc?4:2048)==0);transmit_data(2048,len,0xfe,true);deselect();
 card.strict=true;
 // A multi-write crossing the end must not extend the backing image.
 CHECK(command(25,hc?tail/512:tail)==0);transmit_data(tail,len,0xfc,false);
 uint8_t reject[512];memset(reject,0x7b,len);exchange(0xfc);
 for(unsigned i=0;i<len;i++)exchange(reject[i]);
 uint16_t reject_crc=crc16_data(reject,len);exchange(reject_crc>>8);exchange(reject_crc&255);
 CHECK((exchange(255)&31)==SD_DATA_WRITE_ERR);exchange(0xfd);wait_ready();deselect();
 CHECK(command(13,0)==0);CHECK(exchange(255)==0x04);deselect();
 // When CMD59 disables CRC, dummy write CRC is accepted as SPI specifies.
 CHECK(command(59,0)==0);deselect();
 CHECK(command(24,hc?6:3072)==0);exchange(0xfe);
 for(unsigned i=0;i<len;i++)exchange(reject[i]);
 exchange(reject_crc>>8);exchange((reject_crc&255)^1);
 CHECK((exchange(255)&31)==SD_DATA_ACCEPTED);wait_ready();deselect();
 memcpy(expected+3072,reject,len);
 CHECK(command(59,1)==0);deselect();
 // Erase two complete physical sectors, even after CMD16(256).
 CHECK(command(38,0)==SD_R1_ERASE_SEQ);deselect();
 CHECK(command(32,hc?8:4096)==0);deselect();CHECK(command(33,hc?9:4608)==0);deselect();
 CHECK(command(38,0)==0);wait_ready();deselect();memset(expected+4096,255,1024);
 CHECK(command(17,hc?8:4096)==0);receive_data(4096,len);deselect();
 CHECK(command(32,hc?sizeof expected/512:sizeof expected)==SD_R1_ADDR_ERR);deselect();
 CHECK(command(13,0)==0);CHECK(exchange(255)==0x80);deselect();
 CHECK(command(13,0)==0);CHECK(exchange(255)==0);deselect();
 // CMD0 restores the default transfer length, and leaves the card idle.
 CHECK(command(0,0)==1);deselect();CHECK(card.block_len==512);
 sd_close(&card);
 f=fopen(path,"rb");CHECK(f);uint8_t buf[4096];for(unsigned i=0;i<sizeof expected;i+=sizeof buf){CHECK(fread(buf,1,sizeof buf,f)==sizeof buf);CHECK(!memcmp(buf,expected+i,sizeof buf));}CHECK(fgetc(f)==EOF);fclose(f);
 CHECK(remove(path)==0);
 fprintf(stdout,"%s: single/multi-block, partial lengths, CRC, boundaries and full-image preservation PASS\n",hc?"SDHC":"SDSC");
}
static void test_large_image(const char *path){
 FILE *f=fopen(path,"wb");CHECK(f);
#ifdef _WIN32
 CHECK(_fseeki64(f,(int64_t)(4ULL<<30)-1,SEEK_SET)==0);
#else
 CHECK(fseeko(f,(off_t)(4ULL<<30)-1,SEEK_SET)==0);
#endif
 CHECK(fputc(0,f)!=EOF);CHECK(fclose(f)==0);
 initialise(true,path);CHECK(csd_capacity()==(4ULL<<30));
 uint32_t block=0x400001;uint8_t data[512];for(int i=0;i<512;i++)data[i]=(uint8_t)(i^0xa5);
 CHECK(command(24,block)==0);exchange(0xfe);for(int i=0;i<512;i++)exchange(data[i]);
 uint16_t crc=crc16_data(data,512);exchange(crc>>8);exchange(crc&255);
 CHECK((exchange(255)&31)==SD_DATA_ACCEPTED);wait_ready();deselect();
 CHECK(command(17,block)==0);uint8_t actual[512];receive_register(actual,512);CHECK(!memcmp(actual,data,512));deselect();
 sd_close(&card);CHECK(remove(path)==0);
 fprintf(stdout,"4 GiB sparse image: CSD and read/write above 2 GiB PASS\n");
}
int main(int argc,char **argv){
 if(argc!=2){fprintf(stderr,"Usage: sd_spi_test DISPOSABLE_IMAGE_PATH\n");return 2;}
 FILE *existing=fopen(argv[1],"rb");if(existing){fclose(existing);fprintf(stderr,"Refusing to overwrite existing image\n");return 2;}
 CHECK(crc16_data((const uint8_t *)"123456789",9)==0x31c3);
 test_card(false,argv[1]);test_card(true,argv[1]);test_large_image(argv[1]);
 sd_init(&card,2000000,true);card.enabled=true;selected=true;for(int i=0;i<32;i++)CHECK(exchange(255)==255);CHECK(command(0,0)==255);
 fprintf(stdout,"No-card MISO pull-up PASS; %u checks passed\n",checks);return 0;
}
