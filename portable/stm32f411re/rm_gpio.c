#include "portable/rm_gpio_port.h"

#include <stddef.h>
#include <stdint.h>

#include "portable/rm_gpio.h"
#include "stm32f411xe.h"
#include "stm32f4xx_hal.h"

struct rm_gpio_resource {
  rm_resource_id_t id;
  GPIO_TypeDef *port;
  uint16_t pin;
};

/*
    Only resources listed here can be acquired by user code. Kernel pins such
    as UART, SPI flash, DMA and service lines must not be added to this table.
*/
static const struct rm_gpio_resource gpio_resources[] = {
    {.id = RM_GPIO_LED0, .port = GPIOA, .pin = GPIO_PIN_5},
};

static const struct rm_gpio_resource *Find_Resource(rm_resource_id_t id) {
  for (size_t i = 0; i < sizeof(gpio_resources) / sizeof(gpio_resources[0]);
       i++) {
    if (gpio_resources[i].id == id) return &gpio_resources[i];
  }
  return 0;
}

static void Enable_GPIO_Clock(GPIO_TypeDef *port) {
  if (port == GPIOA) {
    __HAL_RCC_GPIOA_CLK_ENABLE();
  } else if (port == GPIOB) {
    __HAL_RCC_GPIOB_CLK_ENABLE();
  } else if (port == GPIOC) {
    __HAL_RCC_GPIOC_CLK_ENABLE();
  } else if (port == GPIOD) {
    __HAL_RCC_GPIOD_CLK_ENABLE();
  } else if (port == GPIOE) {
    __HAL_RCC_GPIOE_CLK_ENABLE();
  } else if (port == GPIOH) {
    __HAL_RCC_GPIOH_CLK_ENABLE();
  }
}

static int Convert_Mode(rm_gpio_mode_t mode, uint32_t *hal_mode) {
  switch (mode) {
    case RM_GPIO_INPUT:
      *hal_mode = GPIO_MODE_INPUT;
      return 1;
    case RM_GPIO_OUTPUT_PUSH_PULL:
      *hal_mode = GPIO_MODE_OUTPUT_PP;
      return 1;
    case RM_GPIO_OUTPUT_OPEN_DRAIN:
      *hal_mode = GPIO_MODE_OUTPUT_OD;
      return 1;
    default:
      return 0;
  }
}

static int Convert_Pull(rm_gpio_pull_t pull, uint32_t *hal_pull) {
  switch (pull) {
    case RM_GPIO_PULL_NONE:
      *hal_pull = GPIO_NOPULL;
      return 1;
    case RM_GPIO_PULL_UP:
      *hal_pull = GPIO_PULLUP;
      return 1;
    case RM_GPIO_PULL_DOWN:
      *hal_pull = GPIO_PULLDOWN;
      return 1;
    default:
      return 0;
  }
}

static int Convert_Speed(rm_gpio_speed_t speed, uint32_t *hal_speed) {
  switch (speed) {
    case RM_GPIO_SPEED_LOW:
      *hal_speed = GPIO_SPEED_FREQ_LOW;
      return 1;
    case RM_GPIO_SPEED_MEDIUM:
      *hal_speed = GPIO_SPEED_FREQ_MEDIUM;
      return 1;
    case RM_GPIO_SPEED_HIGH:
      *hal_speed = GPIO_SPEED_FREQ_HIGH;
      return 1;
    case RM_GPIO_SPEED_VERY_HIGH:
      *hal_speed = GPIO_SPEED_FREQ_VERY_HIGH;
      return 1;
    default:
      return 0;
  }
}

int pRM_GPIO_Is_Valid(rm_resource_id_t id) { return Find_Resource(id) != 0; }

eos_err_code_t pRM_GPIO_Configure(rm_resource_id_t id, rm_gpio_mode_t mode,
                                  rm_gpio_pull_t pull, rm_gpio_speed_t speed) {
  const struct rm_gpio_resource *resource = Find_Resource(id);
  if (resource == 0) return EOS_ERR_NO_ENTRY;

  uint32_t hal_mode;
  uint32_t hal_pull;
  uint32_t hal_speed;
  if (!Convert_Mode(mode, &hal_mode) || !Convert_Pull(pull, &hal_pull) ||
      !Convert_Speed(speed, &hal_speed)) {
    return EOS_ERR_INVALID_ARGUMENT;
  }

  Enable_GPIO_Clock(resource->port);

  // Avoid driving a stale output level while the pin is switched to output.
  if (mode != RM_GPIO_INPUT)
    HAL_GPIO_WritePin(resource->port, resource->pin, GPIO_PIN_RESET);

  GPIO_InitTypeDef init = {0};
  init.Pin = resource->pin;
  init.Mode = hal_mode;
  init.Pull = hal_pull;
  init.Speed = hal_speed;
  HAL_GPIO_Init(resource->port, &init);
  return EOS_ERR_OK;
}

eos_err_code_t pRM_GPIO_Write(rm_resource_id_t id, uint32_t level) {
  const struct rm_gpio_resource *resource = Find_Resource(id);
  if (resource == 0) return EOS_ERR_NO_ENTRY;
  if (level > 1u) return EOS_ERR_INVALID_ARGUMENT;

  HAL_GPIO_WritePin(resource->port, resource->pin,
                    level != 0u ? GPIO_PIN_SET : GPIO_PIN_RESET);
  return EOS_ERR_OK;
}

int32_t pRM_GPIO_Read(rm_resource_id_t id) {
  const struct rm_gpio_resource *resource = Find_Resource(id);
  if (resource == 0) return EOS_ERR_NO_ENTRY;

  return HAL_GPIO_ReadPin(resource->port, resource->pin) == GPIO_PIN_SET ? 1
                                                                         : 0;
}

eos_err_code_t pRM_GPIO_Release(rm_resource_id_t id) {
  const struct rm_gpio_resource *resource = Find_Resource(id);
  if (resource == 0) return EOS_ERR_NO_ENTRY;

  Enable_GPIO_Clock(resource->port);

  // A task that exits or faults must not leave an output driving the board.
  GPIO_InitTypeDef init = {0};
  init.Pin = resource->pin;
  init.Mode = GPIO_MODE_INPUT;
  init.Pull = GPIO_NOPULL;
  init.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(resource->port, &init);
  return EOS_ERR_OK;
}
