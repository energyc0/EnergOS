#include <stdint.h>

#include "lfs_config.h"
#include "LittleFS/lfs.h"
#include "kassert.h"
#include "portable/stm32f411re/w25q64.h"
#include "portable/uart.h"
#include "stm32f411xe.h"
#include "stm32f4xx_hal_gpio.h"
#include "stm32f4xx_hal_spi.h"
#include "task.h"

/*
static const char task_message_1[] __attribute__((section(".user_rodata"))) =
    "p1\n";
static const char task_message_2[] __attribute__((section(".user_rodata"))) =
    "p2\n";

static const struct msg_and_time arg1
    __attribute__((section(".user_rodata"))) = {.msg = task_message_1,
                                                .sleep_time = 200};
static const struct msg_and_time arg2
    __attribute__((section(".user_rodata"))) = {.msg = task_message_2,
                                                .sleep_time = 400};
*/
#define W25Q64_SPI SPI1
#define CS_PIN GPIO_PIN_4
#define CS_PORT GPIOA
#define CS_GPIO_CLK_ENABLE() __HAL_RCC_GPIOA_CLK_ENABLE()
#define MY_VAR_VALUE (0xDEADBEEF)
#define MY_VAR_ADDR (0x00)

extern const struct lfs_config cfg;

lfs_t lfs;
lfs_file_t file;

void main() {
  // Task_Create("p1", Printer, (void *)&arg1, T_USER);
  // Task_Create("p2", Printer, (void *)&arg2, T_USER);
  //   Task_Create("bad_task", Bad_Task, 0, T_USER);
  //   Task_Create("Shell", Shell_Start, 0, T_USER);
  w25q64_handle_t handler;
  SPI_HandleTypeDef hspi = {0};

  CS_GPIO_CLK_ENABLE();
  GPIO_InitTypeDef gpio_init = {0};
  gpio_init.Pin = CS_PIN;
  gpio_init.Pull = GPIO_PULLUP;
  gpio_init.Mode = GPIO_MODE_OUTPUT_PP;
  gpio_init.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &gpio_init);

  kassert(pW25Q64_Init(&handler, &hspi, W25Q64_SPI, CS_PORT, CS_PIN) == 0);
  uint32_t jedec_id = pW25Q64_Read_JEDEC_ID(&handler);
  kassert(jedec_id == W25Q64_JEDEC_ID);

  struct lfs_config fs_cfg = cfg;
  fs_cfg.context = &handler;

  int err = lfs_mount(&lfs, &fs_cfg);

  // reformat if we can't mount the filesystem
  // this should only happen on the first boot
  if (err) {
    lfs_format(&lfs, &fs_cfg);
    lfs_mount(&lfs, &fs_cfg);
  }

  char buf[512];
  struct lfs_file_config file_cfg = {.buffer = buf};

  // read current count
  uint32_t boot_count = 0;
  lfs_file_opencfg(&lfs, &file, "boot_count", LFS_O_RDWR | LFS_O_CREAT,
                   &file_cfg);
  lfs_file_read(&lfs, &file, &boot_count, sizeof(boot_count));

  // update boot count
  boot_count += 1;
  lfs_file_rewind(&lfs, &file);
  lfs_file_write(&lfs, &file, &boot_count, sizeof(boot_count));

  // remember the storage is not updated until the file is closed successfully
  lfs_file_close(&lfs, &file);

  // release any resources we were using
  lfs_unmount(&lfs);

  pUART_Send_String((uint8_t *)"Boot count: ");
  pUART_Send_Int(boot_count);
  pUART_Send_String((uint8_t *)"\n\r");
  Scheduler_Start();
}
