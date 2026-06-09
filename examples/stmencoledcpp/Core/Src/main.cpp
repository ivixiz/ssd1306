/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */

/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "SSD1306.hpp"
#include "libbenc.hpp"

#include "stm32g474xx.h"
#include "stm32g4xx_hal.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
struct InputSnapshot {
  EBAction action = EBAction::None;
  bool turn = false;
  int8_t dir = 1;
  bool turnHeld = false;
  bool buttonRaw = false;
  bool fast = false;
  uint8_t fastRaw = 0;
  uint16_t fastStep = 1;
  uint32_t adaptiveStep = 1;
  int32_t counter = 0;
  bool press = false;
  bool click = false;
  bool hold = false;
  bool step = false;
  bool release = false;
  bool releaseHold = false;
  bool releaseStep = false;
  bool hasClicks = false;
  uint8_t clicks = 0;
  bool pressing = false;
  bool holding = false;
  bool waiting = false;
  bool busy = false;
  uint16_t pressMs = 0;
  uint16_t holdMs = 0;
  uint16_t stepMs = 0;
  uint16_t repeatSteps = 0;
  bool pressed1s = false;
  bool held500ms = false;
  bool stepped500ms = false;
  uint32_t callbacks = 0;
};

struct AppState {
  uint8_t page = 0;
  EBAction lastAction = EBAction::None;
  uint32_t lastActionAt = 0;
  uint8_t finalizedClicks = 0;
  VirtEncButton::engv number;
  uint8_t textScale = 1;
  bool textInverse = false;
  bool textAutoNewline = true;
  uint8_t graphicFill = OLED_STROKE;
  int16_t graphicPhase = 0;
  uint8_t bitmapMode = BUF_ADD;
  uint8_t contrast = 0x7F;
  bool displayInverted = false;
  bool flipH = false;
  bool flipV = false;
  bool powerOn = true;
  bool encoderReverse = false;
  uint8_t encoderType = EB_STEP4_LOW;
};
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

COM_InitTypeDef BspCOMInit;
I2C_HandleTypeDef hi2c1;
DMA_HandleTypeDef hdma_i2c1_tx;

SPI_HandleTypeDef hspi2;

/* USER CODE BEGIN PV */
extern UART_HandleTypeDef hcom_uart[];
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_I2C1_Init(void);
static void MX_SPI2_Init(void);
/* USER CODE BEGIN PFP */
SSD_OLED<I2C_HandleTypeDef, SSD1306_128x32, OLED_BUFFER> oled(&hi2c1, 0x3C);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
EncButtonT<// using template
    Pin{GPIOB_BASE, GPIO_PIN_4},
    Pin{GPIOB_BASE, GPIO_PIN_5},
    Pin{GPIOB_BASE, GPIO_PIN_10},
    PinMode{GPIO_PULLUP, GPIO_MODE_IT_RISING_FALLING},
    PinMode{GPIO_PULLDOWN, GPIO_MODE_IT_RISING_FALLING}
> enc;

static uint32_t callbackCount = 0;
static constexpr uint8_t PAGE_COUNT = 7;
static constexpr uint8_t TEST_BITMAP[8] = {
  0x3C, 0x42, 0xA5, 0x81, 0xA5, 0x99, 0x42, 0x3C
};

static void encoderCallback()
{
  callbackCount++;
}

static const char *actionName(EBAction action)
{
  switch (action)
  {
    case EBAction::Press: return "PRESS";
    case EBAction::Hold: return "HOLD";
    case EBAction::Step: return "STEP";
    case EBAction::Release: return "RELEASE";
    case EBAction::Click: return "CLICK";
    case EBAction::Clicks: return "CLICKS";
    case EBAction::Turn: return "TURN";
    case EBAction::ReleaseHold: return "REL-H";
    case EBAction::ReleaseHoldClicks: return "REL-HC";
    case EBAction::ReleaseStep: return "REL-S";
    case EBAction::ReleaseStepClicks: return "REL-SC";
    case EBAction::Timeout: return "TIMEOUT";
    default: return "-";
  }
}

static const char *encoderTypeName(uint8_t type)
{
  switch (type)
  {
    case EB_STEP4_HIGH: return "4H";
    case EB_STEP2: return "2";
    case EB_STEP1: return "1";
    default: return "4L";
  }
}

static uint8_t nextEncoderType(uint8_t type)
{
  switch (type)
  {
    case EB_STEP4_LOW: return EB_STEP4_HIGH;
    case EB_STEP4_HIGH: return EB_STEP2;
    case EB_STEP2: return EB_STEP1;
    default: return EB_STEP4_LOW;
  }
}

static const char *fillName(uint8_t fill)
{
  switch (fill)
  {
    case OLED_CLEAR: return "CLR";
    case OLED_FILL: return "FILL";
    default: return "LINE";
  }
}

static uint8_t nextFill(uint8_t fill)
{
  switch (fill)
  {
    case OLED_STROKE: return OLED_FILL;
    case OLED_FILL: return OLED_CLEAR;
    default: return OLED_STROKE;
  }
}

static const char *modeName(uint8_t mode)
{
  switch (mode)
  {
    case BUF_SUBTRACT: return "SUB";
    case BUF_REPLACE: return "REPL";
    default: return "ADD";
  }
}

static uint8_t nextMode(uint8_t mode, int8_t direction)
{
  if (direction > 0)
  {
    return mode == BUF_ADD ? BUF_SUBTRACT :
           mode == BUF_SUBTRACT ? BUF_REPLACE : BUF_ADD;
  }
  return mode == BUF_ADD ? BUF_REPLACE :
         mode == BUF_REPLACE ? BUF_SUBTRACT : BUF_ADD;
}

static uint8_t changePage(uint8_t page, int8_t direction)
{
  int next = static_cast<int>(page) + direction;
  if (next < 0) next = PAGE_COUNT - 1;
  if (next >= PAGE_COUNT) next = 0;
  return static_cast<uint8_t>(next);
}

static void setEncoderConfig(bool reverse, uint8_t type)
{
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();
  enc.setEncReverse(reverse);
  enc.setEncType(type);
  if (primask == 0) __enable_irq();
}

static void resetEncoderCounter()
{
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();
  enc.counter = 0;
  if (primask == 0) __enable_irq();
}

static InputSnapshot readInput(uint32_t adaptiveMantissa)
{
  InputSnapshot input;
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();

  enc.tick();
  input.action = enc.getAction();
  input.turn = enc.turn();
  input.dir = enc.dir();
  input.turnHeld = enc.turnH();
  input.buttonRaw = enc.readBtn();
  input.fast = enc.fast();
  input.fastRaw = enc.fstepRaw();
  input.fastStep = enc.fstep();
  input.adaptiveStep = enc.fstep(adaptiveMantissa, 3);
  input.counter = enc.counter;
  input.press = enc.press();
  input.click = enc.click();
  input.hold = enc.hold();
  input.step = enc.step();
  input.release = enc.release();
  input.releaseHold = enc.releaseHold();
  input.releaseStep = enc.releaseStep();
  input.hasClicks = enc.hasClicks();
  input.clicks = enc.getClicks();
  input.pressing = enc.pressing();
  input.holding = enc.holding();
  input.waiting = enc.waiting();
  input.busy = enc.busy();
  input.pressMs = enc.pressFor();
  input.holdMs = enc.holdFor();
  input.stepMs = enc.stepFor();
  input.repeatSteps = enc.getSteps();
  input.pressed1s = enc.pressFor(1000);
  input.held500ms = enc.holdFor(500);
  input.stepped500ms = enc.stepFor(500);
  input.callbacks = callbackCount;
  if (input.action == EBAction::Timeout) enc.timeout();

  if (primask == 0) __enable_irq();
  return input;
}

static void renderPage(const AppState& app, const InputSnapshot& input, uint32_t now)
{
  oled.invertText(false);
  oled.autoPrintln(false);
  oled.textMode(BUF_REPLACE);
  oled.setScale(1);
  oled.clear();
  oled.home();

  switch (app.page)
  {
    case 0:
      oled.print("1/7 ENCODER H+TURN");
      oled.setCursor(0, 8);
      oled.printf("cnt=%ld dir=%+d", static_cast<long>(input.counter), input.dir);
      oled.setCursor(0, 16);
      oled.printf("fast=%u raw=%u",
                  static_cast<unsigned>(input.fast),
                  static_cast<unsigned>(input.fastRaw));
      oled.setCursor(0, 24);
      oled.printf("%s R%u S%u A%lu",
                  encoderTypeName(app.encoderType),
                  static_cast<unsigned>(app.encoderReverse),
                  static_cast<unsigned>(input.fastStep),
                  static_cast<unsigned long>(input.adaptiveStep));
      break;

    case 1:
    {
      const char *action =
          now - app.lastActionAt < 1500 ? actionName(app.lastAction) : "-";
      const uint8_t eventBits =
          input.press |
          (input.click << 1) |
          (input.hold << 2) |
          (input.step << 3) |
          (input.release << 4) |
          (input.releaseHold << 5) |
          (input.releaseStep << 6);
      const uint8_t stateBits =
          input.pressing |
          (input.holding << 1) |
          (input.waiting << 2) |
          (input.busy << 3);
      const uint8_t durationBits =
          input.pressed1s |
          (input.held500ms << 1) |
          (input.stepped500ms << 2);

      oled.print("2/7 BUTTON EVENTS");
      oled.setCursor(0, 8);
      oled.printf("%s c%u cb%lu", action,
                  static_cast<unsigned>(app.finalizedClicks),
                  static_cast<unsigned long>(input.callbacks));
      oled.setCursor(0, 16);
      oled.printf("E%02X S%X D%X",
                  static_cast<unsigned>(eventBits),
                  static_cast<unsigned>(stateBits),
                  static_cast<unsigned>(durationBits));
      oled.setCursor(0, 24);
      oled.printf("%ums h%u s%u n%u",
                  static_cast<unsigned>(input.pressMs),
                  static_cast<unsigned>(input.holdMs),
                  static_cast<unsigned>(input.stepMs),
                  static_cast<unsigned>(input.repeatSteps));
      break;
    }

    case 2:
      oled.print("3/7 ENG VALUE");
      oled.setCursor(0, 8);
      oled.setScale(2);
      oled.printf("%.2f%c", app.number.mant(), app.number.prefix());
      oled.setScale(1);
      oled.setCursor(0, 24);
      oled.printf("step=%lu e%d s%d",
                  static_cast<unsigned long>(input.adaptiveStep),
                  app.number.v.exp3,
                  app.number.v.sign);
      break;

    case 3:
      if (app.textScale < 4)
      {
        oled.printf("4/7 TEXT x%u I%u A%u",
                    static_cast<unsigned>(app.textScale),
                    static_cast<unsigned>(app.textInverse),
                    static_cast<unsigned>(app.textAutoNewline));
        oled.setCursor(0, 8);
      }
      oled.setScale(app.textScale);
      oled.invertText(app.textInverse);
      oled.autoPrintln(app.textAutoNewline);
      oled.print(app.textScale == 4 ? "Aя" : "C++ Ёж: Привет UTF-8 wrap");
      break;

    case 4:
      oled.printf("5/7 GRAPH %s p%d", fillName(app.graphicFill), app.graphicPhase);
      oled.dot(2, 10, 1);
      oled.lineH(31, 0, 127, 1);
      oled.lineV(0, 8, 31, 1);
      oled.line(4, 30, 32 + app.graphicPhase, 9, 1);
      oled.rect(36, 9, 62, 29, OLED_STROKE);
      oled.circle(76, 19, 10, app.graphicFill);
      oled.roundRect(90, 9, 126, 30, app.graphicFill);
      break;

    case 5:
    {
      oled.printf("6/7 BITMAP %s", modeName(app.bitmapMode));
      oled.drawBitmap(2, 10, TEST_BITMAP, 8, 8, 0, app.bitmapMode);
      oled.drawBitmap(16, 12, TEST_BITMAP, 8, 8, 1, BUF_ADD);
      oled.rect(30, 9, 47, 26, OLED_FILL);
      oled.drawBitmap(35, 14, TEST_BITMAP, 8, 8, 0, BUF_SUBTRACT);
      oled.drawBitmap(55, 11, TEST_BITMAP, 8, 8, 0, BUF_REPLACE);
      oled.textMode(BUF_ADD);
      oled.setCursor(70, 9);
      oled.print("ADD");
      oled.textMode(BUF_REPLACE);
      oled.setCursor(70, 20);
      oled.print("REPL");

      for (uint8_t x = 123; x < 128; x++)
      {
        for (uint8_t page = 0; page < 4; page++)
        {
          oled._oled_buffer[x * 4 + page] =
              ((x + page) & 1) == 0 ? 0xAA : 0x55;
        }
      }

      uint16_t nonzero = 0;
      for (uint16_t i = 0; i < BUFSIZE_128x32; i++)
      {
        if (oled._oled_buffer[i] != 0) nonzero++;
      }
      oled.setCursor(96, 0);
      oled.printf("N%u", static_cast<unsigned>(nonzero));
      break;
    }

    default:
      oled.print("7/7 OLED HARDWARE");
      oled.setCursor(0, 8);
      oled.printf("C%u I%u H%u V%u",
                  static_cast<unsigned>(app.contrast),
                  static_cast<unsigned>(app.displayInverted),
                  static_cast<unsigned>(app.flipH),
                  static_cast<unsigned>(app.flipV));
      oled.setCursor(0, 16);
      oled.print("clicks: I/H/V");
      oled.setCursor(0, 24);
      oled.printf("hold power=%u", static_cast<unsigned>(app.powerOn));
      break;
  }

  if (app.page == 6) oled.update(0, 0, 127, 31);
  else oled.update();
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_I2C1_Init();
  MX_SPI2_Init();
  /* USER CODE BEGIN 2 */
  enc.init();
  enc.setFastTimeout(120);
  enc.setFastStepTimeout(40);
  enc.setEncISR(true);
  enc.setBtnLevel(true);
  enc.setDebTimeout(50);
  enc.setClickTimeout(500);
  enc.setHoldTimeout(600);
  enc.setStepTimeout(200);
  enc.setTimeout(1000);
  enc.attach(encoderCallback);
  /* USER CODE END 2 */

  /* Initialize led */
  BSP_LED_Init(LED_GREEN);

  /* Initialize USER push-button, will be used to trigger an interrupt each time it's pressed.*/
  BSP_PB_Init(BUTTON_USER, BUTTON_MODE_EXTI);

  /* Initialize COM1 port (115200, 8 bits (7-bit data + 1 stop bit), no parity */
  BspCOMInit.BaudRate   = 115200;
  BspCOMInit.WordLength = COM_WORDLENGTH_8B;
  BspCOMInit.StopBits   = COM_STOPBITS_1;
  BspCOMInit.Parity     = COM_PARITY_NONE;
  BspCOMInit.HwFlowCtl  = COM_HWCONTROL_NONE;
  if (BSP_COM_Init(COM1, &BspCOMInit) != BSP_ERROR_NONE)
  {
    Error_Handler();
  }

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  oled.init();
  oled.setContrast(0x7F);
  oled.setScale(1);
  oled.autoPrintln(false);

  AppState app;
  app.number.constrain(500.0f, -500.0f, -3);
  app.number.set(250.0f);

  uint32_t lastDraw = HAL_GetTick() - 40;
  bool dirty = true;
  while (1)
  {
    const uint32_t mantissa =
        app.number.v.mant < 0 ? static_cast<uint32_t>(-app.number.v.mant)
                              : static_cast<uint32_t>(app.number.v.mant);
    const InputSnapshot input = readInput(mantissa);
    const uint32_t now = HAL_GetTick();

    if (input.action != EBAction::None)
    {
      app.lastAction = input.action;
      app.lastActionAt = now;
      dirty = true;
    }

    if (input.turn)
    {
      if (input.turnHeld || input.buttonRaw)
      {
        app.page = changePage(app.page, input.dir);
      }
      else
      {
        switch (app.page)
        {
          case 2:
          {
            const int32_t delta =
                input.dir > 0 ? static_cast<int32_t>(input.adaptiveStep)
                              : -static_cast<int32_t>(input.adaptiveStep);
            enc.kstep(app.number, delta);
            break;
          }

          case 3:
          {
            int scale = static_cast<int>(app.textScale) + input.dir;
            if (scale < 1) scale = 1;
            if (scale > 4) scale = 4;
            app.textScale = static_cast<uint8_t>(scale);
            break;
          }

          case 4:
            app.graphicPhase += input.dir;
            if (app.graphicPhase < 0) app.graphicPhase = 24;
            if (app.graphicPhase > 24) app.graphicPhase = 0;
            break;

          case 5:
            app.bitmapMode = nextMode(app.bitmapMode, input.dir);
            break;

          case 6:
            if (input.dir > 0)
            {
              app.contrast = app.contrast > 247 ? 255 : app.contrast + 8;
            }
            else
            {
              app.contrast = app.contrast < 8 ? 0 : app.contrast - 8;
            }
            oled.setContrast(app.contrast);
            break;

          default:
            break;
        }
      }
    }

    if (input.hasClicks)
    {
      app.finalizedClicks = input.clicks;
      switch (app.page)
      {
        case 0:
          if (input.clicks == 1)
          {
            app.encoderReverse = !app.encoderReverse;
            setEncoderConfig(app.encoderReverse, app.encoderType);
          }
          else if (input.clicks == 2)
          {
            app.encoderType = nextEncoderType(app.encoderType);
            setEncoderConfig(app.encoderReverse, app.encoderType);
          }
          else if (input.clicks == 3)
          {
            resetEncoderCounter();
          }
          else
          {
            app.encoderReverse = false;
            app.encoderType = EB_STEP4_LOW;
            setEncoderConfig(false, EB_STEP4_LOW);
          }
          break;

        case 2:
          if (input.clicks == 1) app.number.set(0.0f);
          else if (input.clicks == 2) app.number.set(250.0f);
          else app.number.set(-250.0f);
          break;

        case 3:
          if (input.clicks == 1)
          {
            app.textInverse = !app.textInverse;
          }
          else if (input.clicks == 2)
          {
            app.textAutoNewline = !app.textAutoNewline;
          }
          else
          {
            app.textInverse = false;
            app.textAutoNewline = true;
          }
          break;

        case 4:
          for (uint8_t i = 0; i < input.clicks; i++)
          {
            app.graphicFill = nextFill(app.graphicFill);
          }
          break;

        case 5:
          for (uint8_t i = 0; i < input.clicks; i++)
          {
            app.bitmapMode = nextMode(app.bitmapMode, 1);
          }
          break;

        case 6:
          if (input.clicks == 1)
          {
            app.displayInverted = !app.displayInverted;
            oled.invert(app.displayInverted);
          }
          else if (input.clicks == 2)
          {
            app.flipH = !app.flipH;
            oled.flipH(app.flipH);
          }
          else if (input.clicks == 3)
          {
            app.flipV = !app.flipV;
            oled.flipV(app.flipV);
          }
          else
          {
            app.displayInverted = false;
            app.flipH = false;
            app.flipV = false;
            oled.invert(false);
            oled.flipH(false);
            oled.flipV(false);
          }
          break;

        default:
          break;
      }
    }

    if (app.page == 6 && input.hold)
    {
      app.powerOn = !app.powerOn;
      oled.setPower(app.powerOn);
      dirty = true;
    }

    if (input.pressing || !app.powerOn) BSP_LED_On(LED_GREEN);
    else BSP_LED_Off(LED_GREEN);

    const bool liveRefresh =
        app.page == 1 &&
        (input.busy || now - app.lastActionAt < 1600);
    if ((dirty || liveRefresh) && now - lastDraw >= 40)
    {
      lastDraw = now;
      renderPage(app, input, now);
      dirty = false;
    }

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1_BOOST);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = RCC_PLLM_DIV4;
  RCC_OscInitStruct.PLL.PLLN = 85;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = RCC_PLLQ_DIV2;
  RCC_OscInitStruct.PLL.PLLR = RCC_PLLR_DIV2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{

  /* USER CODE BEGIN I2C1_Init 0 */
  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */
  /* USER CODE END I2C1_Init 1 */
  hi2c1.Instance = I2C1;
  hi2c1.Init.Timing = 0x20801E61;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Analogue filter
  */
  if (HAL_I2CEx_ConfigAnalogFilter(&hi2c1, I2C_ANALOGFILTER_ENABLE) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Digital filter
  */
  if (HAL_I2CEx_ConfigDigitalFilter(&hi2c1, 0) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */
  /* USER CODE END I2C1_Init 2 */

}

/**
  * @brief SPI2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI2_Init(void)
{

  /* USER CODE BEGIN SPI2_Init 0 */
  /* USER CODE END SPI2_Init 0 */

  /* USER CODE BEGIN SPI2_Init 1 */
  /* USER CODE END SPI2_Init 1 */
  /* SPI2 parameter configuration*/
  hspi2.Instance = SPI2;
  hspi2.Init.Mode = SPI_MODE_MASTER;
  hspi2.Init.Direction = SPI_DIRECTION_2LINES;
  hspi2.Init.DataSize = SPI_DATASIZE_4BIT;
  hspi2.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi2.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi2.Init.NSS = SPI_NSS_SOFT;
  hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_4;
  hspi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi2.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi2.Init.CRCPolynomial = 7;
  hspi2.Init.CRCLength = SPI_CRC_LENGTH_DATASIZE;
  hspi2.Init.NSSPMode = SPI_NSS_PULSE_ENABLE;
  if (HAL_SPI_Init(&hspi2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI2_Init 2 */
  /* USER CODE END SPI2_Init 2 */

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMAMUX1_CLK_ENABLE();
  __HAL_RCC_DMA1_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA1_Channel1_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Channel1_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel1_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOF_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /*Configure GPIO pins : PB10 PB4 PB5 */
  GPIO_InitStruct.Pin = GPIO_PIN_10|GPIO_PIN_4|GPIO_PIN_5;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(EXTI4_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI4_IRQn);

  HAL_NVIC_SetPriority(EXTI9_5_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);

  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if(GPIO_Pin == GPIO_PIN_4 || GPIO_Pin == GPIO_PIN_5)
    {
        enc.tickISR();
    }
}
/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
