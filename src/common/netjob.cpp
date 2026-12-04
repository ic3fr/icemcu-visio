// ============================================================================
//  netjob.cpp
// ============================================================================
#include "netjob.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

static SemaphoreHandle_t sLock = nullptr;
static volatile NetJobFn sFn = nullptr;
static volatile int sId = 0, sDoneId = 0;
static volatile bool sBusy = false, sDone = false, sOk = false;

static void netTask(void*){
  for (;;){
    if (sFn){
      NetJobFn fn = sFn;
      xSemaphoreTake(sLock, portMAX_DELAY);
      bool ok = fn();
      xSemaphoreGive(sLock);
      sDoneId = sId; sOk = ok;
      sFn = nullptr;
      sDone = true;                      // la boucle principale lira le resultat
      sBusy = false;
    }
    vTaskDelay(pdMS_TO_TICKS(30));
  }
}

void netJobsStart(uint32_t stackBytes){
  if (sLock) return;
  sLock = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(netTask, "net", stackBytes, nullptr, 1, nullptr, 0);
}

bool netJobBusy(){ return sBusy || sDone; }

bool netJobPost(int id, NetJobFn fn){
  if (netJobBusy() || !fn) return false;
  sId = id; sBusy = true;
  sFn = fn;
  return true;
}

bool netJobTake(int& id, bool& ok){
  if (!sDone) return false;
  id = sDoneId; ok = sOk;
  sDone = false;
  return true;
}

bool netDataTryLock(){ return sLock && xSemaphoreTake(sLock, 0) == pdTRUE; }
void netDataUnlock(){ if (sLock) xSemaphoreGive(sLock); }
