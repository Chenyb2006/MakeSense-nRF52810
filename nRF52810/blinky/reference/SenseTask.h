#ifndef __SENSE_TASK_H_
#define __SENSE_TASK_H_

#include "LMP91000.h"
#include "main.h"
#include "math.h"
#include "usart.h"
#include <stdio.h>

void
runMultiVoltsSenseTask (uint8_t gain,
                        int16_t preV,
                        uint32_t t0,
                        int16_t v1,
                        uint32_t t1,
                        int16_t v2,
                        uint32_t t2,
                        uint16_t samples,
                        uint8_t range);

void
runCommonSenseTask (uint8_t gain, int16_t bias, uint32_t time, uint16_t samples, uint8_t range);

#endif
