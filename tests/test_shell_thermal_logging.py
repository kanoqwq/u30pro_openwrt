"""Execute the native shell estimator with failed/healthy fake thermal zones."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

TOP = Path(__file__).resolve().parents[1]
DRIVER = TOP/'devices/u30pro/native/kernel/ums9632/overlay/drivers/unisoc_platform/thermal_sensor/u30pro_sprd_shell_thm.c'


class ShellThermalLogging(unittest.TestCase):
    @unittest.skipUnless(shutil.which('cc'), 'requires host C compiler')
    def test_wcn_error_noise_is_quiet_without_changing_fallback_or_hot_readings(self):
        source=DRIVER.read_text()
        constants='\n'.join(line for line in source.splitlines() if line.startswith(('#define SHELL_THM_', '#define COEFF(', '#define HTY(')))
        callbacks=source[source.index('static int shell_virt_temp('):source.index('static void shell_work(')]
        callbacks+=source[source.index('static int shell_get_temp('):source.index('static const struct thermal_zone_device_ops')]
        prelude=r'''
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
static int warnings, debug_messages, recoveries;
static unsigned long long now=100;
#define ktime_get_boottime_ns() (++now)
#define pr_info_ratelimited(...) (++recoveries)
#define smp_store_release(p,v) (*(p)=(v))
#define smp_load_acquire(p) (*(p))
#define READ_ONCE(x) (x)
#define thermal_zone_device_priv(tz) ((void *)(tz))
#define pr_warn_ratelimited(...) (++warnings)
#define dev_dbg_ratelimited(...) (++debug_messages)
#define div_s64(a,b) ((a)/(b))
#define WRITE_ONCE(a,b) ((a)=(b))
struct thermal_zone_device { int value, error; };
static int thermal_zone_get_temp(struct thermal_zone_device *tz,int *value) {
 if(tz->error)return tz->error;
 *value=tz->value;return 0;
}
struct shell_sensor {
 void *dev; int nsensor, ntemp, index; const char **sensor_names;
 struct thermal_zone_device **ntc, *board; int *coeff,*hty_temp,*ntc_temp_diff;
 int const_temp,virt_temp_diff,last_temp,cur_temp; bool init_flag,have_temp;
 bool f50; int open_ntc; unsigned long long invalid_since_ns;
};
'''
        checks=r'''
int main(void) {
 struct thermal_zone_device wcn={40000,-EIO},board={43000,0};
 struct thermal_zone_device *sensors[]={&wcn}; const char *names[]={"wcn-thmzone"};
 int coeff[]={10000},history[]={25000};
 struct shell_sensor s={.nsensor=1,.ntemp=1,.sensor_names=names,.ntc=sensors,
  .board=&board,.coeff=coeff,.hty_temp=history,.last_temp=120000,.init_flag=true};
 for(int i=0;i<100;i++) { shell_update(&s); if(!s.have_temp||s.cur_temp!=43000)return 1; }
 if(warnings||debug_messages!=100)return 2;
 wcn.error=0;s.last_temp=120000;
 shell_update(&s);if(s.cur_temp!=40000)return 3;
 wcn.value=125000;
 shell_update(&s);if(s.cur_temp!=43000||warnings!=1)return 4;
 names[0]="pa-thmzone";wcn.error=-EIO;
 shell_update(&s);if(s.cur_temp!=43000||warnings!=2)return 5;
 board.error=-EIO;s.cur_temp=57000;
 shell_update(&s);if(s.have_temp||!s.invalid_since_ns||warnings!=4)return 6;
 board.error=wcn.error=0;wcn.value=124872;names[0]="wcn-thmzone";
 shell_update(&s);shell_update(&s);if(warnings!=6)return 7;
 s.f50=true;
 for(int i=0;i<720;i++) { shell_update(&s); if(s.cur_temp!=43000)return 8; }
 if(warnings!=7)return 9;
 wcn.value=124873;shell_update(&s);shell_update(&s);if(warnings!=9)return 10;
 wcn.value=124872;shell_update(&s);if(warnings!=10)return 11;
 wcn.value=41000;shell_update(&s);if(s.cur_temp!=41000||s.open_ntc||recoveries!=1)return 12;
 wcn.value=124872;shell_update(&s);if(warnings!=11)return 13;
 board.error=-EIO;shell_update(&s);if(warnings!=12)return 14;
 board.error=0;names[0]="pa-thmzone";
 shell_update(&s);shell_update(&s);if(warnings!=14)return 15;
 names[0]="usb-thmzone";shell_update(&s);shell_update(&s);if(warnings!=15)return 16;
 wcn.error=-EIO;shell_update(&s);if(warnings!=16)return 17;
 int step[]={250,250},out;
 s.ntc_temp_diff=step;s.virt_temp_diff=200;
 board.value=49000;wcn.error=0;wcn.value=124872;
 history[0]=25000;s.last_temp=25000;
 shell_update(&s);
 if(!s.init_flag||s.index||s.cur_temp!=49000)return 18;
 wcn.value=50000;shell_update(&s);
 if(s.init_flag||s.cur_temp!=50000||history[0]!=50000||s.invalid_since_ns)return 19;
 wcn.value=52000;shell_update(&s);
 if(s.cur_temp!=50200||history[0]!=50250)return 20;
 board.error=wcn.error=-EIO;shell_update(&s);
 unsigned long long since=s.invalid_since_ns;
 if(s.have_temp||!since||shell_get_temp((void *)&s,&out)!=-ENODATA)return 21;
 shell_update(&s);if(s.invalid_since_ns!=since)return 22;
 /* Partial sensor sets must restart a multi-period warmup. */
 struct thermal_zone_device aux={42000,0};
 struct thermal_zone_device *pair[]={&wcn,&aux};
 const char *zones[]={"usb-thmzone","pa-thmzone"};
 int samples[]={25000,25000,25000,25000}, weights[]={2500,2500,2500,2500};
 s.nsensor=2;s.ntemp=2;s.ntc=pair;s.sensor_names=zones;s.hty_temp=samples;s.coeff=weights;
 board.error=wcn.error=0;wcn.value=50000;shell_update(&s);
 if(!s.init_flag||s.index!=1||s.cur_temp!=49000||s.invalid_since_ns)return 23;
 aux.error=-EIO;shell_update(&s);if(!s.init_flag||s.index||s.cur_temp!=49000)return 24;
 aux.error=0;aux.value=58000;wcn.value=60000;shell_update(&s);
 if(!s.init_flag||s.index!=1||s.cur_temp!=49000)return 25;
 shell_update(&s);
 if(s.init_flag||s.index||shell_get_temp((void *)&s,&out)||out!=59000)return 26;
 return 0;
}
'''
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);path=root/'shell.c';binary=root/'shell'
            path.write_text(prelude+constants+'\n'+callbacks+checks)
            subprocess.run(['cc','-std=c99','-Wall','-Werror','-no-pie','-fsanitize=address,undefined',str(path),'-o',str(binary)],check=True)
            subprocess.run([str(binary)],check=True)


if __name__ == '__main__': unittest.main()
