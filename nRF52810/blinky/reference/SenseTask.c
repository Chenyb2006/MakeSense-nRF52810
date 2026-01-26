#include "SenseTask.h"
#define DATA_BUFFER_SIZE 256
uint32_t dac_data;
uint32_t sample_count;
uint32_t write_index;
float measurement_buffer[DATA_BUFFER_SIZE];
float avg;
float desired_dac_out[13];
// 设置DAC输出对应电压并给出LMP91000需要设置的偏置电压值
// bias单位为mV
void
setBias (int32_t bias)
{
//  float max_dac_out = 0;
//  float divider_level = BIAS_00PCT;
//  if (bias < 0) LMP91000_SetBiasSign (BIASSIGN_NEG);
//  else LMP91000_SetBiasSign (BIASSIGN_POS);

//  for (int i = 0; i < 13; i++) { desired_dac_out[i] = bias / TIA_BIAS[i + 1]; }
//  for (int i = 0; i < 13; i++) {
//    if (desired_dac_out[i] > max_dac_out && desired_dac_out[i] < OP_VOLT) {
//      max_dac_out = desired_dac_out[i];
//      divider_level = i + 1;
//    }
//  }
//  dac_data = (max_dac_out / OP_VOLT) * 4095;
	LMP91000_SetBiasSign (BIASSIGN_POS);
	lmp91000.vref = 2500;	// 单位mV
  LMP91000_SetBias (BIAS_04PCT);
  HAL_DAC_SetValue (&hdac1, DAC_CHANNEL_1, DAC_ALIGN_12B_R, 3150);
}

float
getBufferAverage ()
{

  if (sample_count == 0) { return 0.0f; }
  float sum = 0.0f;

  // 遍历所有有效的样本进行求和
  for (uint32_t i = 0; i < sample_count; i++) { sum += measurement_buffer[i]; }
  // 返回平均值
  return sum / sample_count;
}

void
runMultiVoltsSenseTask (uint8_t gain,
                        int16_t preV,
                        uint32_t t0,
                        int16_t v1,
                        uint32_t t1,
                        int16_t v2,
                        uint32_t t2,
                        uint16_t samples,
                        uint8_t range)
{
  lmp91000.shortFET = DISABLE_SHORTFET;
  lmp91000.gain_level = gain;
  lmp91000.rload = RLOAD_010;
  lmp91000.intz = INTZ_50PCT;
  lmp91000.bias = BIAS_00PCT;
  LMP91000_StatusUpdate ();

  char header[64];
  const char *unit = (range == 12) ? "pA" : (range == 9) ? "nA" : (range == 6) ? "uA" : (range == 3) ? "mA" : "?";
  int len = snprintf (header, sizeof (header), "Voltage(mV),Time(ms),Current(%s)\r\n", unit);
  HAL_UART_Transmit (&huart1, (uint8_t *)header, len, HAL_MAX_DELAY);

  int16_t voltages[3] = {preV, v1, v2};
  uint32_t times[3] = {t0, t1, t2};

  for (int i = 0; i < 3; i++) {
    setBias (voltages[i]);
    uint32_t interval = times[i] / samples;

    uint32_t start = HAL_GetTick ();
    while (HAL_GetTick () - start < times[i]) {
      // 计算并打印 每次的电压、时间、电流
      int32_t txV = OP_VOLT * TIA_BIAS[lmp91000.bias] * (lmp91000.bias_sign == BIASSIGN_NEG ? -1 : 1);
      float current = pow (10, range) * LMP91000_GetCurrent ();

      char buf[64];
      int n = snprintf (buf, sizeof (buf), "%d,%u,%.3f\r\n", txV, HAL_GetTick (), current);
      HAL_UART_Transmit (&huart1, (uint8_t *)buf, n, HAL_MAX_DELAY);

      HAL_Delay (interval);
    }
  }

  lmp91000.bias = BIAS_00PCT;
  LMP91000_StatusUpdate ();
}

void
runCommonSenseTask (uint8_t gain, int16_t bias, uint32_t time, uint16_t samples, uint8_t range)
{
  lmp91000.shortFET = DISABLE_SHORTFET;
  lmp91000.gain_level = gain;
  lmp91000.rload = RLOAD_010;
  lmp91000.intz = INTZ_50PCT;
  lmp91000.bias = BIAS_00PCT;
  LMP91000_StatusUpdate ();

  

  char header[64];
  const char *unit = (range == 12) ? "pA" : (range == 9) ? "nA" : (range == 6) ? "uA" : (range == 3) ? "mA" : "?";
  int len = snprintf (header, sizeof (header), "Voltage(mV),Time(ms),Current(%s)\r\n", unit);
  HAL_UART_Transmit (&huart1, (uint8_t *)header, len, HAL_MAX_DELAY);

  setBias (bias);
	
	LMP91000_ReadbackAllRegisters (&readback_regs);
	
  uint32_t interval = time / samples;

  uint32_t start = HAL_GetTick ();
  while (HAL_GetTick () - start < time) {
    // 计算并打印 每次的电压、时间、电流
    int32_t txV = OP_VOLT * TIA_BIAS[lmp91000.bias] * (lmp91000.bias_sign == BIASSIGN_NEG ? -1 : 1);
    float current = LMP91000_GetCurrent (); // current单位为mA

    char buf[64];
    int n = snprintf (buf, sizeof (buf), "%d,%u,%.3f\r\n", txV, HAL_GetTick (), current);
    HAL_UART_Transmit (&huart1, (uint8_t *)buf, n, HAL_MAX_DELAY);

    measurement_buffer[write_index] = current;
    write_index = (write_index + 1) % DATA_BUFFER_SIZE;
    if (sample_count < DATA_BUFFER_SIZE) { sample_count++; }
		
    HAL_Delay (interval);
  }
	avg = getBufferAverage();
	LMP91000_SetBias (BIAS_00PCT);
	//HAL_Delay(10000); // 让电荷重新分布
}
