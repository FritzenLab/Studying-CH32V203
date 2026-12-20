#include "ch32v20x.h"
#include "debug.h"

volatile uint32_t tick10ms = 0;
volatile uint8_t toggleLED = 0;
volatile uint8_t analogTick = 0;   // 1 count = 10 ms; main() acts when it reaches 5 (50 ms)

#define LED_PIN GPIO_Pin_2
#define LED_ACTIVE_HIGH 1          // set to 0 if the LED is wired to 3V3 (lit when the pin is LOW)
static uint8_t ledState = 0;  

#define PWM_PERIOD 28000   // TIM2 auto-reload value: PWM frequency = 144 MHz / (PWM_PERIOD + 1) ~= 5.14 kHz
                           // (the counter is 16-bit, so PWM_PERIOD can't exceed 65535)

#define AVG_SIZE 4                 // number of samples averaged (4 x 50 ms = 200 ms window)

typedef struct {
    uint32_t readings[AVG_SIZE];   // circular buffer with the last AVG_SIZE samples
    uint8_t  readIndex;            // slot that will be overwritten next (the oldest sample)
    uint32_t total;                // running sum of the buffer
} MovingAverage;

// Global variables have static storage, so they start zeroed: no init function needed.
static MovingAverage analogAvg;

// The pointer replaces the class's implicit "this": the same function can serve
// several averages (e.g. one MovingAverage per ADC channel).
static uint32_t MovingAverage_Update(MovingAverage *avg, uint32_t newValue)
{
    avg->total -= avg->readings[avg->readIndex];   // drop the oldest sample
    avg->readings[avg->readIndex] = newValue;
    avg->total += newValue;
    avg->readIndex++;
    if (avg->readIndex >= AVG_SIZE) avg->readIndex = 0;
    return avg->total / AVG_SIZE;
}

// https://github.com/openwch/ch32v20x/blob/main/EVT/EXAM/SRC/Peripheral/inc/ch32v20x.h
// TIM3 IRQ handler declaration required by the WCH RISC-V interrupt ABI.
//void TIM3_IRQHandler(void) __attribute__((interrupt("WCH-Interrupt-fast")));
void TIM3_IRQHandler(void) __attribute__((interrupt));

// TIM3 interrupt service routine.
// Keep ISR work short: update state/flags rather than doing lengthy operations.
void TIM3_IRQHandler(void)
{
    if (TIM_GetITStatus(TIM3, TIM_IT_Update) != RESET)
    {
        TIM_ClearITPendingBit(TIM3, TIM_IT_Update);

        tick10ms++; 
        analogTick++;       
        if(tick10ms > 19){
            tick10ms= 0;
            toggleLED = !toggleLED;   
        }
    }
}
void timerInit()
{
    TIM_TimeBaseInitTypeDef timer = {0};

    // https://github.com/openwch/arduino_core_ch32/blob/main/system/CH32V20x/SRC/Peripheral/src/ch32v20x_tim.c
    // Enable the APB1 clock supplying TIM3.
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);

    timer.TIM_Prescaler = 14399; // For a 18MHz clock and 100uS, 1799. For 144MHz clock and 100us, 14399
    timer.TIM_Period = 99;
    timer.TIM_ClockDivision = TIM_CKD_DIV1;
    timer.TIM_CounterMode = TIM_CounterMode_Up;

    TIM_TimeBaseInit(TIM3, &timer);

    // Enable TIM3 update interrupt.
    TIM_ITConfig(TIM3, TIM_IT_Update, ENABLE);

    // Configure the RISC-V interrupt controller.
    NVIC_InitTypeDef nvic = {0};

    nvic.NVIC_IRQChannel = TIM3_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 1;
    nvic.NVIC_IRQChannelSubPriority = 0;
    nvic.NVIC_IRQChannelCmd = ENABLE;

    NVIC_Init(&nvic);

    // Start TIM3.
    TIM_Cmd(TIM3, ENABLE);
}

void Output_Init(void){
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    GPIO_InitStructure.GPIO_Pin = LED_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStructure);
}
static void LED_Control(uint8_t on)
{
    ledState = on;
    uint8_t level = LED_ACTIVE_HIGH ? on : !on;
    // GPIO_WriteBit takes a BitAction (Bit_RESET / Bit_SET):
    // https://github.com/openwch/ch32v20x/blob/main/EVT/EXAM/SRC/Peripheral/inc/ch32v20x_gpio.h
    GPIO_WriteBit(GPIOB, LED_PIN, level ? Bit_SET : Bit_RESET);
}
void ADC_InitPot(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    ADC_InitTypeDef  ADC_InitStructure  = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_ADC1, ENABLE);

    // ADC clock = PCLK2 / (2, 4, 6 or 8) and must not exceed 14 MHz
    // (reference manual, section 3.4.2, RCC_CFGR0 ADCPRE):
    // https://static.chipdip.ru/lib/820/DOC059820997.pdf
    // At 144 MHz, even /8 gives 18 MHz, so halve APB2 first (72 MHz), then /6 = 12 MHz.
    // https://github.com/openwch/ch32v20x/blob/main/EVT/EXAM/SRC/Peripheral/inc/ch32v20x_rcc.h
    RCC_PCLK2Config(RCC_HCLK_Div2);
    RCC_ADCCLKConfig(RCC_PCLK2_Div6);

    // GPIO_Mode_AIN = analog input (digital input buffer disconnected)
    GPIO_InitStructure.GPIO_Pin  = GPIO_Pin_1;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    // https://github.com/openwch/ch32v20x/blob/main/EVT/EXAM/SRC/Peripheral/inc/ch32v20x_adc.h
    ADC_DeInit(ADC1);
    ADC_InitStructure.ADC_Mode               = ADC_Mode_Independent;
    ADC_InitStructure.ADC_ScanConvMode       = DISABLE;   // single channel
    ADC_InitStructure.ADC_ContinuousConvMode = DISABLE;   // one conversion per software trigger
    ADC_InitStructure.ADC_ExternalTrigConv   = ADC_ExternalTrigConv_None;
    ADC_InitStructure.ADC_DataAlign          = ADC_DataAlign_Right;
    ADC_InitStructure.ADC_NbrOfChannel       = 1;
    ADC_Init(ADC1, &ADC_InitStructure);

    ADC_Cmd(ADC1, ENABLE);

    // Self-calibration after power-up (same sequence as WCH's ADC examples)
    ADC_ResetCalibration(ADC1);
    while(ADC_GetResetCalibrationStatus(ADC1));
    ADC_StartCalibration(ADC1);
    while(ADC_GetCalibrationStatus(ADC1));
}

uint16_t Pot_Read(void)
{
    // ADC_Channel_1 = PA1. 239.5-cycle sampling time suits a high-impedance source like a pot.
    // https://github.com/openwch/ch32v20x/blob/main/EVT/EXAM/SRC/Peripheral/inc/ch32v20x_adc.h
    ADC_RegularChannelConfig(ADC1, ADC_Channel_1, 1, ADC_SampleTime_239Cycles5);
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
    while(!ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC));   // wait for end of conversion (~21 us)
    return ADC_GetConversionValue(ADC1);             // 0..4095 (12 bits)
}

void PWM_Init(void)
{
    GPIO_InitTypeDef        GPIO_InitStructure = {0};
    TIM_TimeBaseInitTypeDef timeBase           = {0};
    TIM_OCInitTypeDef       oc                 = {0};

    // AFIO is only strictly needed for pin remaps; enabled here to be safe
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_AFIO, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);

    // GPIO_Mode_AF_PP = alternate-function push-pull: the pin is driven by the timer (TIM2_CH1)
    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_0;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    // PWM frequency = timer clock / (prescaler+1) / (period+1) = 144 MHz / 1 / 4096 ~= 35 kHz.
    // Period 4095 gives 12-bit resolution, the same range as the ADC reading.
    // https://github.com/openwch/ch32v20x/blob/main/EVT/EXAM/SRC/Peripheral/inc/ch32v20x_tim.h
    timeBase.TIM_Prescaler     = 0;
    timeBase.TIM_Period        = PWM_PERIOD;
    timeBase.TIM_ClockDivision = TIM_CKD_DIV1;
    timeBase.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM2, &timeBase);

    // PWM mode 1: output is high while counter < compare value (pulse)
    oc.TIM_OCMode      = TIM_OCMode_PWM1;
    oc.TIM_OutputState = TIM_OutputState_Enable;
    oc.TIM_Pulse       = 0;                    // start with 0% duty
    oc.TIM_OCPolarity  = TIM_OCPolarity_High;
    TIM_OC1Init(TIM2, &oc);

    // Preload: a new compare value only takes effect at the next period, so no glitches mid-cycle
    TIM_OC1PreloadConfig(TIM2, TIM_OCPreload_Enable);
    TIM_ARRPreloadConfig(TIM2, ENABLE);

    TIM_Cmd(TIM2, ENABLE);
}
int main(void) {
    //RCC->CFGR0 |= RCC_HPRE_DIV1; // DIV1 is 144MHz (in which case this line is not even necessary).
    // DIV8 is from 144MHz to 18MHz ( /8 )
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_1);
    timerInit();   
    Output_Init();
    ADC_InitPot();
    PWM_Init();
    uint16_t analogValue = 0;   // last pot reading, 0..4095
    
    while (1) {
        LED_Control(toggleLED);           
        // Every 5 ticks of 10 ms = 50 ms: read the pot and update the PWM duty
        if (analogTick >= 5) {
            analogTick = 0;
            analogValue = MovingAverage_Update(&analogAvg, Pot_Read());
            // Scale the 12-bit reading (0..4095) to the PWM range (0..PWM_PERIOD) so duty = analogValue / 4095.
            // The cast avoids a 16-bit overflow in the multiplication (4095 * 28000 ~= 115 million).
            TIM_SetCompare1(TIM2, (uint32_t)analogValue * PWM_PERIOD / 4095);
        }
    }
}

void NMI_Handler(void) {}
void HardFault_Handler(void)
{
    while (1)
    {
    }
}