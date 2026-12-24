"""Host tests with actual F50 driver C and simulated board, files and firmware."""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

DR = Path(__file__).resolve().parents[1] / 'devices/u30pro/native/kernel/ums9632/overlay/drivers/unisoc_platform'
AIC = DR / 'aic8800/aic8800_fdrv'
CC = os.environ.get('CC') or shutil.which('clang') or shutil.which('cc')


def section(path, start, end):
    src = path.read_text()
    i = src.index(start)
    return src[i:src.index(end, i + len(start))]


def run_c(code):
    with tempfile.TemporaryDirectory() as d:
        path = Path(d) / 'test.c'
        path.write_text(code)
        exe = path.with_suffix('')
        subprocess.run([CC, '-pthread', '-O1', '-g', '-std=gnu11', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-Werror=implicit-function-declaration',
                        str(path), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True, timeout=10)


@unittest.skipUnless(CC, 'requires host C compiler')
class F50Tests(unittest.TestCase):
    @staticmethod
    def rf_fixture():
        code = r'''
#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <limits.h>
#define sizeof_field(t,f) sizeof(((t *)0)->f)
typedef uint64_t u64;
typedef uint32_t u32,u32_l;
typedef uint8_t u8_l;
typedef uint16_t u16;
#define RF_WRITE_FILE_GKI
#define FW_RF_CALIB_FILE "aic_rf_calib.bin"
#define AICWFDBG(level,...) do { if((level)==1)errors++; } while(0)
#define LOGERROR 1
#define LOGINFO 0
#define RWNX_DBG(...)
#define PRODUCT_ID_AIC8800D80X2 5
#define PRODUCT_ID_AIC8800D80 4
#define PRODUCT_ID_AIC8800DW 3
#define PRODUCT_ID_AIC8800DC 2
#define PRODUCT_ID_AIC8801 1
#define spin_lock_bh(p) assert(!(*(p))++)
#define spin_unlock_bh(p) assert(--(*(p))==0)
#define rwnx_msg_zalloc(a,b,c,n) calloc(1,n)
#define printk(...) ((void)0)
typedef struct { int enable,xtal_cap,xtal_cap_fine; } xtal_cap_conf_t;
#define get_userconfig_xtal_cap(ptr) ((void)0)
struct chip { int chipid; };
struct rwnx_hw { struct chip *sdiodev; int rf_calib_lock; unsigned char rf_calib_buffer[536]; bool rf_calib_ready,rf_calib_sending; u64 rf_calib_generation; };
static loff_t file_size;
static int errors, opens, closes, wire_len, send_error, custom, allocations, read_error;
'''
        code += section(AIC/'lmac_msg.h', '#define DRIVER_GET_WIFI_CALRES_MAGIC_NUM', 'struct mm_get_mac_addr_req')
        code += section(AIC/'rwnx_cmds.h', 'struct rwnx_d80x2_reply {', 'struct rwnx_cmd {')
        code += r'''
#define FW_PATH_MAX_LEN 200
#define aic_fw_path "/odm/firmware/aic8800"
#define custom_path "/mnt/vendor"
#define custom_fw "aic_userconfig_8800d80x2.txt"
#define __getname() malloc(4096)
#define __putname(p) free(p)
#define IS_ERR(p) ((intptr_t)(p)<0)
#define IS_ERR_OR_NULL(p) (IS_ERR(p)||!(p))
#define PTR_ERR(p) ((intptr_t)(p))
#define O_RDONLY 0
#define i_size_read(p) file_size
#define kzalloc(n,f) (allocations++,calloc(1,n))
#define kfree free
#define MD5_CTX int
#define MD5Init(...)
#define MD5Update(...)
#define MD5Final(...)
struct device {int unused;};
struct file {long f_pos;};
static struct file *filp_open(const char *p,int flags,int mode){
 opens++;
 if(!strncmp(p,"/mnt/vendor/",12) && !custom)return (void *)(intptr_t)-ENOENT;
 if(file_size<0)return (void *)(intptr_t)file_size;
 return calloc(1,sizeof(struct file));
}
static void filp_close(struct file *f,void *v){closes++;free(f);}
static ssize_t kernel_read(struct file *fp,void *buf,int size,long *p){
 if(read_error)return read_error;
 *p+=size;memset(buf,0x5a,size);return size;
}
#define LINUX_VERSION_CODE 612
#define KERNEL_VERSION(a,b,c) 413
'''
        code += section(AIC/'rwnx_platform.c', 'static int rwnx_load_firmware(', '/**\n * rwnx_plat_bin_fw_upload_2')
        code += r'''
#define MM_SET_RF_CALIB_CFM 1
static int rwnx_send_msg(struct rwnx_hw *h,void *req,int cf,int id,void *reply){
 struct mm_set_rf_calib_req_v2 *cmd=req;
 struct mm_set_rf_calib_cfm_v2 data={.rxgain_24g_addr=123};
 assert(cmd->cal_cfg_24g==0x0f8f && cmd->cal_cfg_5g==0x0f0f);
 if(file_size==536){
  assert(cmd->cal_res.magic_num==DRIVER_SET_WIFI_CALRES_MAGIC_NUM && !cmd->cal_res.calib_flag);
  assert(cmd->cal_res.res_data[133]==0x5a5a5a5a);
 }else{
  assert(cmd->cal_res.magic_num==DRIVER_GET_WIFI_CALRES_MAGIC_NUM && cmd->cal_res.calib_flag==0x4f);
 }
 free(req);
 memset(data.cal_res.res_data,0xa5,sizeof(data.cal_res.res_data));
 if(!send_error)rwnx_copy_rf_reply(reply,&data,wire_len);
 return send_error;
}
'''
        code += '#ifdef RF_WRITE_FILE_GKI\n'
        code += section(AIC/'rwnx_msg_tx.c', 'static int rwnx_plat_rf_file_load_8800d80x2(', 'int rwnx_send_get_macaddr_req(')
        code += r'''
struct wiphy {struct rwnx_hw *hw;};
struct wireless_dev;
struct sk_buff { unsigned char data[536]; };
static int nl_failure;
static struct rwnx_hw *publish;
#define wiphy_priv(w) ((w)->hw)
#define nla_total_size(n) ((n)+4)
#define LOGGER_ATTRIBUTE_GET_RF_CALIB 1
#define kfree_skb free
static struct sk_buff *cfg80211_vendor_cmd_alloc_reply_skb(struct wiphy *w,int n){
 assert(n>=540);return nl_failure==1?NULL:calloc(1,sizeof(struct sk_buff));
}
static int nla_put(struct sk_buff *skb,int key,int n,void *ptr){
 assert(n==536 && key==1);
 if(nl_failure==2)return -1;
 memcpy(skb->data,ptr,n);return 0;
}
static int cfg80211_vendor_cmd_reply(struct sk_buff *skb){
 assert(skb->data[0]==0xa5 && skb->data[535]==0xa5);free(skb);
 if(publish){
  assert(!publish->rf_calib_lock && publish->rf_calib_sending);
  publish->rf_calib_generation++;
  publish->rf_calib_sending=false;
  publish->rf_calib_ready=true;
  publish->rf_calib_buffer[0]=42;
 }
 return nl_failure==3?-EIO:0;
}
'''
        code += section(AIC/'aic_vendor.c','static int aicwf_vendor_get_rf_calib(', '\n#endif')
        code += r'''
int main(void){
 struct chip chip={5};
 struct rwnx_hw hw={.sdiodev=&chip};
 int files[]={-ENOENT,-EACCES,0,535,536,537};
 int replies[]={0,15,16,17,567,568,569,1024};
 assert(sizeof(struct mm_set_rf_calib_cfm_v2)==568);
 for(int i=0;i<6;i++)for(int j=0;j<8;j++)for(int k=0;k<2;k++){
  file_size=files[i];wire_len=replies[j];send_error=k?-EIO:0;
  errors=opens=closes=0;hw.rf_calib_ready=true;
  struct mm_set_rf_calib_cfm cfm={0};
  int rc=rwnx_send_rf_calib_req(&hw,&cfm);
  bool good=wire_len==16||wire_len==568;
  assert(rc==(k?-EIO:good?0:-EPROTO));
  assert(opens==1 && closes==(file_size>=0));
  assert(hw.rf_calib_ready==(!k && wire_len==568 && file_size!=536));
  assert(cfm.rxgain_24g_addr==(!k && good?123:0));
  if(hw.rf_calib_ready)assert(hw.rf_calib_buffer[535]==0xa5 && hw.rf_calib_buffer[0]==0xa5);
  if(!k && good)assert((errors>0)==(file_size!=-ENOENT && file_size!=536));
  assert(!hw.rf_calib_lock);
 }
 struct wiphy w={&hw};
 file_size=-ENOENT;wire_len=568;send_error=0;
 struct mm_set_rf_calib_cfm c={0};
 assert(!rwnx_send_rf_calib_req(&hw,&c));
 nl_failure=1;assert(aicwf_vendor_get_rf_calib(&w,NULL,NULL,0)==-ENOMEM);
 nl_failure=2;assert(aicwf_vendor_get_rf_calib(&w,NULL,NULL,0)==-EMSGSIZE);
 nl_failure=0;assert(!aicwf_vendor_get_rf_calib(&w,NULL,NULL,0));
 assert(aicwf_vendor_get_rf_calib(&w,NULL,NULL,0)==-ENODATA && !hw.rf_calib_lock);
 for(custom=0;custom<=1;custom++){
  u32 *dst=NULL;opens=closes=0;file_size=2860;
  assert(rwnx_request_firmware_common(&hw,&dst,custom_fw)==2860);
  assert(opens==(custom?1:2)&&closes==1);rwnx_release_firmware_common(&dst);
 }
}
'''
        return code

    def test_rf(self):
        run_c(self.rf_fixture())


if __name__ == '__main__':
    unittest.main(verbosity=2)
