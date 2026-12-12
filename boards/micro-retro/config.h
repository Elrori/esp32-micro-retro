// Proposed wiring: verify against the actual development board before flashing.
#define RG_TARGET_NAME "micro-retro"
#define RG_STORAGE_ROOT "/sd"
#define RG_STORAGE_SDSPI_HOST SPI3_HOST
#define RG_STORAGE_SDSPI_SPEED SDMMC_FREQ_DEFAULT
#define RG_AUDIO_USE_INT_DAC 0
#define RG_AUDIO_USE_EXT_DAC 0
#define RG_SCREEN_DRIVER 0
#define RG_SCREEN_HOST SPI2_HOST
#define RG_SCREEN_SPEED 40000000
#define RG_SCREEN_SPI_MODE 3
#define RG_SCREEN_BACKLIGHT 1
#define RG_SCREEN_WIDTH 240
#define RG_SCREEN_HEIGHT 240
#define RG_SCREEN_ROTATION 3 // ST7789 MADCTL 0x60: swap axes and reverse columns (90 degrees).
#define RG_SCREEN_RGB_BGR 0
#define RG_SCREEN_INIT() ILI9341_CMD(0x21);
#define RG_GPIO_LCD_MISO GPIO_NUM_NC
#define RG_GPIO_LCD_MOSI GPIO_NUM_11
#define RG_GPIO_LCD_CLK GPIO_NUM_12
#define RG_GPIO_LCD_CS (-1) // No CS pin; the display module must hold CS low.
#define RG_GPIO_LCD_DC GPIO_NUM_9
#define RG_GPIO_LCD_BCKL GPIO_NUM_14
#define RG_GPIO_LCD_RST GPIO_NUM_13
#define RG_GPIO_SDSPI_MISO GPIO_NUM_16
#define RG_GPIO_SDSPI_MOSI GPIO_NUM_17
#define RG_GPIO_SDSPI_CLK GPIO_NUM_18
#define RG_GPIO_SDSPI_CS GPIO_NUM_15
#define RG_GAMEPAD_GPIO_MAP {\
    {RG_KEY_UP, .num=4, .pullup=1, .level=0},\
    {RG_KEY_DOWN, .num=5, .pullup=1, .level=0},\
    {RG_KEY_LEFT, .num=6, .pullup=1, .level=0},\
    {RG_KEY_RIGHT, .num=7, .pullup=1, .level=0},\
    {RG_KEY_A, .num=1, .pullup=1, .level=0},\
    {RG_KEY_B, .num=2, .pullup=1, .level=0},\
    {RG_KEY_START, .num=8, .pullup=1, .level=0},\
    {RG_KEY_SELECT, .num=21, .pullup=1, .level=0},\
    {RG_KEY_MENU, .num=0, .pullup=1, .level=0},\
    {RG_KEY_L, .num=39, .pullup=1, .level=0},\
    {RG_KEY_R, .num=40, .pullup=1, .level=0},\
}
#define RG_GPIO_SND_I2S_BCK 41
#define RG_GPIO_PDM_POS GPIO_NUM_47
#define RG_GPIO_PDM_NEG GPIO_NUM_42
