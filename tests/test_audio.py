"""Exercise the PCM path with synthetic transport and scheduler calls."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root = Path(__file__).resolve().parents[1] / 'components/sc_j26'
source = (root / 'j26_router.c').read_text()
src = r"""
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "sc_j26.h"
typedef unsigned TickType_t;
typedef int portMUX_TYPE, StaticSemaphore_t;
typedef void *SemaphoreHandle_t, *TaskHandle_t;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
#define xSemaphoreCreateCountingStatic(a,b,c) (c)
#define xSemaphoreGive(a) (1)
#define xSemaphoreTake(a,b) (1)
#define pdMS_TO_TICKS(n) (n)
#define vTaskDelay(n) ((void)0)
#define xTaskGetCurrentTaskHandle() ((void*)1)
static int tick;
static unsigned xTaskGetTickCount(void){return ++tick;}
static bool ready;
bool j26_ready(void){return ready;}
static int pushes,starts,stops;
static int record(bool on){return 0;}
static int start(void){starts++;return 0;}
static int play(const int16_t *p,size_t n){pushes+=n;return 0;}
static void finish(void){stops++;}
static j26_transport_t j26_io={.record=record,.play_start=start,.play_write=play,.play_finish=finish};
""" + source[source.index('#define J26_MIC_CAP_SAMPLES'):] + r"""
int main(void) {
 int16_t a[4500],out[320];size_t n=42;
 for(int i=0;i<4500;++i)a[i]=i;
 assert(!j26_begin_mic() && !j26_play(a,32));
 ready=true;
 j26_push_pcm(a,100);
 assert(j26_begin_mic());
 assert(j26_read(out,320,&n)&&!n);
 j26_push_pcm(a,4500);
 assert(!j26_read(out,10,&n));
 assert(j26_read(out,320,&n)&&n==320&&out[0]==404&&out[319]==723);
 j26_end_mic();j26_push_pcm(a,100);
 assert(j26_read(out,320,&n)&&!n);
 j26_remote_mic(true);j26_push_pcm(a,100);
 assert(j26_read(out,320,&n)&&n==100);
 j26_remote_mic(false);
 assert(j26_play(a,40)&&j26_play(a+40,60));
 j26_finish();j26_finish();
 assert(starts==1&&stops==1&&pushes==100);
}
"""
with TemporaryDirectory() as d:
    (Path(d)/'cJSON.h').write_text('typedef struct cJSON cJSON;\n')
    exe=Path(d)/'test'
    subprocess.run(['cc','-std=c11','-Wall','-Werror','-I',d,'-I',root/'include','-x','c','-','-o',exe],input=src,text=True,check=True)
    subprocess.run([exe],check=True)
print('SC-J26 audio tests passed')
