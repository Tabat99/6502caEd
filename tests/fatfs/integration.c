/* SPDX-License-Identifier: MIT; Copyright (c) 2026 MJD */
#include "ff.h"
#include "diskio.h"
#include "sd.h"
#include "spi_platform.h"
#include <string.h>
#include <stdlib.h>
static sd_t card;
static int cs=1,clk,mosi=1;
static unsigned commands[64], checks;
#define CHECK(x) do { ++checks; if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);exit(1);} } while(0)
static void update(void){
 int was=card.cmd_pos;
 sd_update(&card,cs!=0,clk!=0,mosi!=0);sd_tick(&card);
 if(was==5 && card.cmd_pos==6)commands[card.cmd_buf[0]&63]++;
}
void sim_spi_cs(int high){cs=high;update();}
void sim_spi_clock(int high){clk=high;update();}
void sim_spi_mosi(int high){mosi=high;update();}
int sim_spi_miso(void){return sd_miso(&card);}
void sim_spi_delay(unsigned us){for(unsigned i=0;i<us*2;i++)sd_tick(&card);}
void sim_spi_init_port(void){cs=1;clk=0;mosi=1;update();}
static unsigned char data[18000],actual[18000];
static const char hello[]="6502caEd independent FAT fixture\r\n";
int main(int argc,char **argv){
 if(argc!=4){fprintf(stderr,"Usage: fatfs_test IMAGE sdsc|sdhc fat16|fat32\n");return 2;}
 // Refuse arbitrary user images: only fixtures with our OEM and serial marker.
 FILE *fixture=fopen(argv[1],"rb");CHECK(fixture);unsigned char boot[512];
 CHECK(fread(boot,1,sizeof boot,fixture)==sizeof boot);
 if(memcmp(boot+3,"6502TEST",8)){
  uint32_t start=(uint32_t)boot[454]|((uint32_t)boot[455]<<8)|((uint32_t)boot[456]<<16)|((uint32_t)boot[457]<<24);
  CHECK(start==2048);CHECK(fseek(fixture,(long)start*512,SEEK_SET)==0);CHECK(fread(boot,1,sizeof boot,fixture)==sizeof boot);
 }
 CHECK(!memcmp(boot+3,"6502TEST",8));unsigned serial=!strcmp(argv[3],"fat32")?67:39;
 CHECK(boot[serial]==0xce&&boot[serial+1]==0xfa&&boot[serial+2]==0x02&&boot[serial+3]==0x65);fclose(fixture);
 sd_init(&card,2000000,true);card.enabled=true;card.card_mode=!strcmp(argv[2],"sdhc")?2:1;
 CHECK(sd_open(&card,argv[1]));
 FATFS fs;FIL file;UINT got;DIR dir;FILINFO info;
 CHECK(f_mount(&fs,"",1)==FR_OK);
 CHECK(fs.fs_type==(!strcmp(argv[3],"fat32")?FS_FAT32:FS_FAT16));
 CHECK(f_opendir(&dir,"/")==FR_OK);int found=0;
 for(;;){CHECK(f_readdir(&dir,&info)==FR_OK);if(!info.fname[0])break;if(!strcmp(info.fname,"HELLO.TXT"))found=1;}
 CHECK(f_closedir(&dir)==FR_OK);CHECK(found);
 CHECK(f_open(&file,"HELLO.TXT",FA_READ)==FR_OK);CHECK(f_read(&file,actual,sizeof actual,&got)==FR_OK);
 CHECK(got==sizeof hello-1&&!memcmp(actual,hello,got));CHECK(f_close(&file)==FR_OK);
 CHECK(f_mkdir("TESTDIR")==FR_OK);
 for(unsigned i=0;i<sizeof data;i++)data[i]=(unsigned char)(i*37+(i>>8));
 CHECK(f_open(&file,"TESTDIR/VERIFY.BIN",FA_CREATE_NEW|FA_WRITE)==FR_OK);
 CHECK(f_write(&file,data,12345,&got)==FR_OK&&got==12345);CHECK(f_sync(&file)==FR_OK);CHECK(f_close(&file)==FR_OK);
 CHECK(f_open(&file,"TESTDIR/VERIFY.BIN",FA_OPEN_APPEND|FA_WRITE)==FR_OK);
 CHECK(f_write(&file,data+12345,sizeof data-12345,&got)==FR_OK&&got==sizeof data-12345);CHECK(f_close(&file)==FR_OK);
 CHECK(f_rename("TESTDIR/VERIFY.BIN","TESTDIR/RESULT.BIN")==FR_OK);
 CHECK(f_open(&file,"DELETE.TMP",FA_CREATE_ALWAYS|FA_WRITE)==FR_OK);CHECK(f_close(&file)==FR_OK);CHECK(f_unlink("DELETE.TMP")==FR_OK);
 CHECK(f_mount(NULL,"",0)==FR_OK);sd_close(&card);
 CHECK(sd_open(&card,argv[1])); // force disk reinitialisation, not cached filesystem state
 CHECK(disk_initialize(0)==0);CHECK(f_mount(&fs,"",1)==FR_OK);
 CHECK(f_open(&file,"TESTDIR/RESULT.BIN",FA_READ)==FR_OK);CHECK(f_size(&file)==sizeof data);
 CHECK(f_read(&file,actual,sizeof actual,&got)==FR_OK&&got==sizeof actual);CHECK(!memcmp(actual,data,sizeof data));CHECK(f_close(&file)==FR_OK);
 CHECK(f_stat("DELETE.TMP",&info)==FR_NO_FILE);CHECK(f_stat("TESTDIR/VERIFY.BIN",&info)==FR_NO_FILE);
 CHECK(f_mount(NULL,"",0)==FR_OK);sd_close(&card);
 CHECK(commands[17]>0&&commands[24]>0&&commands[18]>0&&commands[25]>0&&commands[12]>0);
 printf("%s %s: mount/list/read/create/append/rename/delete/reinsert/readback PASS (%u checks; CMD17=%u CMD18=%u CMD24=%u CMD25=%u CMD12=%u)\n",argv[2],argv[3],checks,commands[17],commands[18],commands[24],commands[25],commands[12]);
 return 0;
}
