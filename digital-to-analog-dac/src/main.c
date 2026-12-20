#include "ch32v20x.h"
#include "debug.h"

volatile uint32_t tick10ms = 0;
volatile uint8_t toggleLED = 0;


#define LED_PIN GPIO_Pin_2
#define LED_ACTIVE_HIGH 1          // set to 0 if the LED is wired to 3V3 (lit when the pin is LOW)
static uint8_t ledState = 0;  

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

int main(void) {
    //RCC->CFGR0 |= RCC_HPRE_DIV1; // DIV1 is 144MHz (in which case this line is not even necessary).
    // DIV8 is from 144MHz to 18MHz ( /8 )
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_1);
    timerInit();   
    Output_Init();    
    
    while (1) {
        LED_Control(toggleLED);           
        
    }
}

void NMI_Handler(void) {}
void HardFault_Handler(void)
{
    while (1)
    {
    }
}