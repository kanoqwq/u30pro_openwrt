"""Execute the real DT parser and probe with a fake resource provider."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

CC = os.environ.get('CC') or shutil.which('cc')
DRIVER = (Path(__file__).resolve().parents[1] /
          'devices/u30pro/native/kernel/ums9632/overlay/drivers/unisoc_platform/'
          'net/sipa_delegate/sipa_delegate.c')


class DelegateDT(unittest.TestCase):
    @unittest.skipUnless(CC, 'requires host C compiler')
    def test_cp_only_and_mapped_probe_matrix(self):
        text = DRIVER.read_text()
        callbacks = text[text.index('static int sipa_dele_parse_dts_cfg('):
                         text.index('static const struct of_device_id')]
        prelude = r'''
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <string.h>
#define EPROBE_DEFER 517
#define IORESOURCE_MEM 1
#define SMSG_CH_COMM_SIPA 2
#define SIPA_RM_RES_PROD_CP 3
#define SIPA_RM_RES_CONS_WWAN_UL 4
#define SIPA_RM_RES_CONS_WWAN_DL 5
#define SIPC_ID_PSCP 6
#define dev_err(...) ((void)0)
#define dev_info(...) ((void)0)
#define dev_err_probe(dev, rc, ...) (rc)
#define pr_debug(...) ((void)0)
#define device_init_wakeup(...) ((void)0)
struct device_node { unsigned props; bool orca; };
struct device { struct device_node *of_node; void *pm_domain; };
struct platform_device { struct device dev; };
struct resource { unsigned start, end; };
struct sipa_delegate_plat_drv_cfg {
 unsigned mem_base,mem_end,reg_base,reg_end,ul_fifo_depth,dl_fifo_depth;
};
static struct sipa_delegate_plat_drv_cfg s_sipa_dele_cfg;
struct sipa_delegator_create_params {
 struct device *pdev;
 struct sipa_delegate_plat_drv_cfg *cfg;
 int chan,prod_id,cons_prod,cons_user,dst;
};
static int calls, fail, power;
static bool sprd_ums9632_external_power_only(void) { return power; }
static bool sipa_rm_is_initialized(void) { return fail != 5; }
static bool of_device_is_compatible(struct device_node *np,const char *name) {
 assert(!strcmp(name,"sprd,orca-sipa-delegate"));
 return np->orca;
}
static bool of_property_present(struct device_node *np,const char *name) {
 const char *names[]={"reg","reg-names","sprd,ul-fifo-depth","sprd,dl-fifo-depth"};
 for(int i=0;i<4;i++) if(!strcmp(name,names[i])) return np->props & (1<<i);
 assert(0);
 return false;
}
static struct resource *platform_get_resource_byname(struct platform_device *p,int type,const char *name) {
 static struct resource resource={1,2};
 assert(type==IORESOURCE_MEM);
 int which=!strcmp(name,"mem-base")?1:!strcmp(name,"reg-base")?2:0;
 assert(which);
 return (p->dev.of_node->props&3)==3 && fail!=which ? &resource : NULL;
}
static int of_property_read_u32(struct device_node *np,const char *name,unsigned *out) {
 if(!of_property_present(np,name)) return -EINVAL;
 if(fail==(!strcmp(name,"sprd,ul-fifo-depth")?3:4)) return -EOVERFLOW;
 *out=32;
 return 0;
}
static int cp_delegator_init(struct sipa_delegator_create_params *params) {
 ++calls;
 assert(params->cfg==&s_sipa_dele_cfg);
 return fail==6 ? -EIO : 0;
}
'''
        checks = r'''
int main(void) {
 struct device_node np={0};
 struct platform_device p={.dev.of_node=&np};
 for(power=0;power<2;power++)
  for(int orca=0;orca<2;orca++)
   for(np.props=0;np.props<16;np.props++) {
    np.orca=orca;
    calls=0;
    int rc=sipa_dele_plat_drv_probe(&p);
    bool skip=power && orca && !np.props;
    assert((rc==0)==(skip || np.props==15));
    assert(calls==(rc==0));
    if(skip) assert(!s_sipa_dele_cfg.mem_base && !s_sipa_dele_cfg.ul_fifo_depth);
   }
 power=1; np.orca=true; np.props=15;
 int errors[]={0,-ENODEV,-ENODEV,-EOVERFLOW,-EOVERFLOW,-EPROBE_DEFER,-EIO};
 for(fail=1;fail<=6;fail++) {
  calls=0;
  assert(sipa_dele_plat_drv_probe(&p)==errors[fail]);
  assert(calls==(fail==6));
 }
}
'''
        with tempfile.TemporaryDirectory() as folder:
            src = Path(folder) / 'delegate.c'
            src.write_text(prelude + callbacks + checks)
            exe = src.with_suffix('')
            pie = ['-no-pie'] if sys.platform == 'linux' else []
            subprocess.run([CC, '-std=gnu11', '-Wall', '-Werror', *pie,
                            '-fsanitize=address,undefined', str(src), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True, timeout=5)


if __name__ == '__main__':
    unittest.main()
