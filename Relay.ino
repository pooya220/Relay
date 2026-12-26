#include <SPI.h>
#include <Ethernet.h>
#include <EEPROM.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <utility/w5100.h>
#include "stm32f1xx.h"


#define SCREEN_WIDTH 128 
#define SCREEN_HEIGHT 64 
#define OLED_RESET    -1 
#define BTN1 PB0
#define BTN2 PB1
#define REMOTE_ACTIVE_LEVEL HIGH  // RX6 D0/D1 are active HIGH
#define EEPROM_SECURE_ADDR 50
#define EEPROM_REMOTE_ADDR 51
#define RELAY1 PA0
#define RELAY2 PA1
#define W5500_RST PA2
#define W5500_INT PA3
#define W5500_CS PA4
#define BATTERY_ADC_PIN PA8   
#define BATTERY_CHRG_PIN PB10
#define BATTERY_STDBY_PIN PB11
#define REMOTE_LED_PIN PB8
#define REMOTE_SW_PIN PB9
#define W25_CS   PB12
#define W25_SCK  PB13
#define W25_MISO PB14
#define W25_MOSI PB15
#define W25_WEB_HEADER_ADDR 0x000000UL
#define W25_WEB_DATA_ADDR   0x001000UL
#define W25_WEB_MAGIC       0x4D415850UL  // multi-page external web format
#define W25_WEB_VERSION     1UL
#define W25_WEB_ASSET_COUNT 4
#define W25_PAGE_HOME       0
#define W25_PAGE_LOGIN      1
#define W25_PAGE_RTC        2
#define W25_PAGE_LOGS       3
#define W25_WEB_MAX_LENGTH  0x0EF000UL  // keep the log banks out of web data
#define W25_LOG_LEGACY_BANK0_ADDR 0x0F0000UL
#define W25_LOG_LEGACY_BANK1_ADDR 0x0F4000UL
#define W25_LOG_LEGACY_BANK_SIZE  0x004000UL
#define W25_LOG_BANK0_ADDR  0x100000UL
#define W25_LOG_BANK1_ADDR  0x120000UL
#define W25_LOG_BANK_SIZE   0x020000UL  // 128 KB per bank
#define W25_LOG_DATA_OFFSET 0x000100UL
#define W25_LOG_MAX_RECORDS 2000
#define W25_LOG_PREVIOUS_MAX_RECORDS 4000
#define W25_LOG_LEGACY_MAX_RECORDS 1000
#define W25_LOG_DEFAULT_PAGE_SIZE 20
#define W25_LOG_READ_CHUNK  100
#define PENDING_LOG_MAX      8
#define W25_LOG_RECORD_MAGIC        0x4C4F4733UL
#define W25_LOG_HEADER_MAGIC        0x4C424B33UL
#define W25_LOG_LEGACY_RECORD_MAGIC 0x4C4F4732UL
#define W25_LOG_LEGACY_HEADER_MAGIC 0x4C424B32UL
#define LOG_RECORD_GUID_PRESENT     0x01U
#define LOG_RECORD_GUID_INVALID     0x02U
#define HTTP_REQUEST_TIMEOUT_MS     3000UL
#define BTN_down PB3
#define BTN_up PB4
#define BTN_SELECT PB5
#define EEPROM_IP 0      
#define EEPROM_SUBNET 4  
#define EEPROM_GATEWAY 8 
#define EEPROM_USER 100
#define EEPROM_PASS 140
#define WEB_SESSION_TIMEOUT_MS 300000UL

// The schematic routes Vsource to PA8 through R38/R39 = 50K/50K.
// TP4056/B1 is a single-cell charger, so the default range is 3.0..4.2 V.
#define BATTERY_DIVIDER_TOP_OHMS    50000UL
#define BATTERY_DIVIDER_BOTTOM_OHMS 50000UL
#define BATTERY_ADC_VREF_MV         3300UL
#define BATTERY_ADC_MAX             4095UL
#define BATTERY_EMPTY_MV            3000UL
#define BATTERY_FULL_MV             4200UL
#define BATTERY_READ_INTERVAL_MS    1000UL
#define BATTERY_STATUS_SAMPLE_MS    50UL
#define BATTERY_FULL_CONFIRM_MS     2500UL
#define NETWORK_STATUS_INTERVAL_MS  250UL
#define NETWORK_ACTIVITY_HOLD_MS    1500UL
// PA8 is the Vsource net in the schematic, but PA8 has no ADC channel on
// STM32F103C8T6. Keep voltage conversion disabled until Vsource is rerouted
// to an actual ADC pin on the PCB.
#define BATTERY_ADC_AVAILABLE       0

struct W25WebAsset {
  uint32_t address;
  uint32_t length;
};

struct W25WebHeader {
  uint32_t magic;
  uint32_t version;
  uint32_t count;
  W25WebAsset assets[W25_WEB_ASSET_COUNT];
};

struct RelayGuid {
  uint8_t bytes[16];
  bool present;
  bool invalid;
};

struct RelayLogRecord;
static const RelayGuid NO_RELAY_GUID = {{0}, false, false};

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
SPIClass *w25SPI = nullptr;
byte mac[] = {0xDE,0xAD,0xBE,0xEF,0xFE,0xED};
EthernetServer server(80);
IPAddress ip, subnet, gateway;

uint32_t w25JedecId = 0;
bool w25Ready = false;
bool w25WebValid = false;
W25WebHeader w25WebHeader;
uint32_t w25LogNextAddress = W25_LOG_BANK0_ADDR + W25_LOG_DATA_OFFSET;
bool w25LogReady = false;
uint8_t w25LogActiveBank = 0;
uint32_t w25LogGeneration = 0;
uint16_t w25LogCount = 0;
uint32_t deviceStartTime = 0;
bool startTimeNeedsSync = true;
unsigned long remoteIgnoreUntil = 0;
uint8_t pendingRelay[PENDING_LOG_MAX];
uint8_t pendingState[PENDING_LOG_MAX];
uint8_t pendingSource[PENDING_LOG_MAX];
uint32_t pendingSourceIp[PENDING_LOG_MAX];
bool pendingGuidPresent[PENDING_LOG_MAX];
bool pendingGuidInvalid[PENDING_LOG_MAX];
uint8_t pendingGuid[PENDING_LOG_MAX][16];
uint8_t pendingRelayCount = 0;
uint32_t w25CapacityBytes = 0;

// The relay drivers in the schematic are active LOW; both relays start OFF.
bool relay1State = false;
bool relay2State = false;
bool secureMode = false;
bool remoteEnabled = true;
enum NetworkIconState {
  NETWORK_UNPLUGGED,
  NETWORK_PLUGGED,
  NETWORK_ACTIVE
};
NetworkIconState networkIconState = NETWORK_UNPLUGGED;
unsigned long networkLastStatusCheck = 0;
unsigned long networkActivityUntil = 0;
int8_t networkLastLoggedLink = -2;
uint32_t webSessionOwnerIp = 0;
unsigned long webSessionCreatedAt = 0;

uint16_t batteryRaw = 0;
uint32_t batteryMilliVolts = 0;
uint8_t batteryPercent = 0;
bool batteryCharging = false;
bool batteryFull = false;
bool batteryPresent = false;
unsigned long batteryLastRead = 0;
bool batteryInitialized = false;
bool oledReady = false;
bool batteryStatusInitialized = false;
bool batteryLastChrgLow = false;
bool batteryNoCellPulseSeen = false;
unsigned long batteryStatusLastSample = 0;
unsigned long batteryFullCandidateSince = 0;

String eUser;
String ePass;

// ===== LCD menu =====
#define MENU_ENTER_HOLD_MS  3000UL
#define MENU_BACK_HOLD_MS   3000UL
#define MENU_IDLE_TIMEOUT_MS 10000UL
#define MENU_DEBOUNCE_MS    80UL
#define MENU_TOP_Y          8
#define MENU_ITEM_Y         24
#define MENU_ITEM_STEP      10
#define MENU_VISIBLE_ITEMS  3
#define MENU_ITEM_X         8
#define MENU_MESSAGE_MS     2000UL
#define REMOTE_LEARN_HOLD_MS   2200UL
#define REMOTE_LEARN_WINDOW_MS 10000UL
#define REMOTE_CLEAR_HOLD_MS    20000UL
#define REMOTE_ACTION_RESULT_MS 1800UL

enum MenuScreen : uint8_t {
  MENU_CLOSED,
  MENU_MAIN,
  MENU_RELAY,
  MENU_NETWORK,
  MENU_NETWORK_EDIT,
  MENU_RESET,
  MENU_REMOTE,
  MENU_REMOTE_LEARN,
  MENU_BATTERY,
  MENU_LOGS
};

enum MenuNetworkEditMode : uint8_t {
  MENU_NET_SELECT_DIGIT,
  MENU_NET_EDIT_DIGIT
};

enum RemoteLearnState : uint8_t {
  REMOTE_LEARN_IDLE,
  REMOTE_LEARN_HOLDING,
  REMOTE_LEARN_WAITING,
  REMOTE_LEARN_CLEARING,
  REMOTE_LEARN_RESULT
};

bool menuActive = false;
MenuScreen menuScreen = MENU_CLOSED;
uint8_t menuIndex = 0;
uint8_t menuNetField = 0;
uint8_t menuNetDigit = 0;
uint8_t menuNetEditMode = MENU_NET_SELECT_DIGIT;
uint8_t menuNetBytes[4] = {0, 0, 0, 0};
uint16_t menuLogCursor = 0;
unsigned long menuLastActivity = 0;
unsigned long menuLastDraw = 0;
bool menuNeedsRedraw = false;
bool menuSelectHeld = false;
unsigned long menuSelectPressedAt = 0;
unsigned long menuLastUpEvent = 0;
unsigned long menuLastDownEvent = 0;
unsigned long menuLastSelectEvent = 0;
bool menuLastUp = false;
bool menuLastDown = false;
bool menuLastSelect = false;
RemoteLearnState remoteLearnState = REMOTE_LEARN_IDLE;
unsigned long remoteLearnStartedAt = 0;
bool remoteLearnKeySeen = false;
bool remoteLearnLastCh1 = false;
bool remoteLearnLastCh2 = false;
bool remoteClearMode = false;
MenuScreen remoteActionReturnScreen = MENU_REMOTE;

bool parseManualRTC(String req, uint32_t &value);
void showRTCPage(EthernetClient &client);
void printPackedIP(Print &out, uint32_t value);
void serviceLCDMenu();
void drawLCDMenu();
void updateOLED();
static void refreshOLEDForStateChange();
void updateBattery();
void updateBatteryChargerStatus();
void updateNetworkStatus();
void markNetworkActivity();
bool resetW5500();
static void drawLCDBattery();
static void drawLCDRemoteLearn();
static void startRemoteLearn();
static void startRemoteClear();
static void stopRemoteLearn();
static void serviceRemoteLearn();
static void pressRemoteSwitch();
static void releaseRemoteSwitch();

uint32_t w25ReadJedecId() {
  uint32_t id = 0;
  w25SPI->beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
  digitalWrite(W25_CS, LOW);
  w25SPI->transfer(0x9F);
  id |= (uint32_t)w25SPI->transfer(0x00) << 16;
  id |= (uint32_t)w25SPI->transfer(0x00) << 8;
  id |= (uint32_t)w25SPI->transfer(0x00);
  digitalWrite(W25_CS, HIGH);
  w25SPI->endTransaction();
  return id;
}

void initW25() {
  pinMode(W25_CS, OUTPUT);
  digitalWrite(W25_CS, HIGH);
  w25SPI = new SPIClass(W25_MOSI, W25_MISO, W25_SCK);
  if (!w25SPI) {
    Serial1.println("W25 SPI ALLOC FAILED");
    return;
  }
  w25SPI->begin();
  delay(2);

  w25JedecId = w25ReadJedecId();
  uint8_t capacityCode = (uint8_t)(w25JedecId & 0xFFU);
  w25CapacityBytes = (capacityCode >= 0x14U && capacityCode <= 0x18U)
                       ? (1UL << capacityCode) : 0;
  w25Ready = (w25JedecId != 0x000000UL && w25JedecId != 0xFFFFFFUL &&
              w25CapacityBytes != 0);

  Serial1.print("W25 JEDEC ID: 0x");
  Serial1.println(w25JedecId, HEX);
  if (w25CapacityBytes) {
    Serial1.print("W25 CAPACITY: ");
    Serial1.print(w25CapacityBytes / (1024UL * 1024UL));
    Serial1.println(" MiB");
  }
  Serial1.println(w25Ready ? "W25 READY" : "W25 NOT FOUND");
}


uint8_t w25ReadStatus() {
  uint8_t status;
  w25SPI->beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
  digitalWrite(W25_CS, LOW);
  w25SPI->transfer(0x05);
  status = w25SPI->transfer(0x00);
  digitalWrite(W25_CS, HIGH);
  w25SPI->endTransaction();
  return status;
}

bool w25WaitReady(unsigned long timeoutMs) {
  unsigned long start = millis();
  while (w25ReadStatus() & 0x01) {
    if (millis() - start >= timeoutMs) return false;
    delay(1);
  }
  return true;
}

void w25WriteEnable() {
  w25SPI->beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
  digitalWrite(W25_CS, LOW);
  w25SPI->transfer(0x06);
  digitalWrite(W25_CS, HIGH);
  w25SPI->endTransaction();
}

bool w25EraseSector(uint32_t address) {
  if (!w25Ready) return false;
  address &= 0xFFFFF000UL;
  w25WriteEnable();
  w25SPI->beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
  digitalWrite(W25_CS, LOW);
  w25SPI->transfer(0x20);
  w25SPI->transfer((address >> 16) & 0xFF);
  w25SPI->transfer((address >> 8) & 0xFF);
  w25SPI->transfer(address & 0xFF);
  digitalWrite(W25_CS, HIGH);
  w25SPI->endTransaction();
  return w25WaitReady(3000);
}

bool w25PageProgram(uint32_t address, const uint8_t *data, uint16_t length) {
  if (!w25Ready || !data || length == 0 || length > 256) return false;
  if (((address & 0xFF) + length) > 256) return false;
  w25WriteEnable();
  w25SPI->beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
  digitalWrite(W25_CS, LOW);
  w25SPI->transfer(0x02);
  w25SPI->transfer((address >> 16) & 0xFF);
  w25SPI->transfer((address >> 8) & 0xFF);
  w25SPI->transfer(address & 0xFF);
  for (uint16_t i = 0; i < length; i++) w25SPI->transfer(data[i]);
  digitalWrite(W25_CS, HIGH);
  w25SPI->endTransaction();
  return w25WaitReady(1000);
}

bool w25WriteBytes(uint32_t address, const uint8_t *data, uint32_t length) {
  while (length) {
    uint16_t pageSpace = 256 - (address & 0xFF);
    uint16_t chunk = length < pageSpace ? (uint16_t)length : pageSpace;
    if (!w25PageProgram(address, data, chunk)) return false;
    address += chunk;
    data += chunk;
    length -= chunk;
  }
  return true;
}

bool w25ReadBytes(uint32_t address, uint8_t *data, uint16_t length) {
  if (!w25Ready || !data || length == 0) return false;
  w25SPI->beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
  digitalWrite(W25_CS, LOW);
  w25SPI->transfer(0x03);
  w25SPI->transfer((address >> 16) & 0xFF);
  w25SPI->transfer((address >> 8) & 0xFF);
  w25SPI->transfer(address & 0xFF);
  for (uint16_t i = 0; i < length; i++) data[i] = w25SPI->transfer(0x00);
  digitalWrite(W25_CS, HIGH);
  w25SPI->endTransaction();
  return true;
}

bool w25LoadWebHeader() {
  W25WebHeader header;
  if (!w25ReadBytes(W25_WEB_HEADER_ADDR, (uint8_t *)&header, sizeof(header))) return false;
  if (header.magic != W25_WEB_MAGIC || header.version != W25_WEB_VERSION ||
      header.count != W25_WEB_ASSET_COUNT) return false;

  uint32_t limit = W25_WEB_DATA_ADDR + W25_WEB_MAX_LENGTH;
  for (uint8_t i = 0; i < W25_WEB_ASSET_COUNT; i++) {
    uint32_t end = header.assets[i].address + header.assets[i].length;
    if (header.assets[i].length == 0 ||
        header.assets[i].address < W25_WEB_DATA_ADDR ||
        end < header.assets[i].address || end > limit) return false;
  }
  w25WebHeader = header;
  return true;
}

void initW25Web() {
  if (!w25Ready) return;
  w25WebValid = w25LoadWebHeader();
  Serial1.println(w25WebValid ? "W25 WEB OK" : "W25 WEB NOT READY");
}

// Minimal STM32 RTC: external 32.768 kHz LSE crystal in the backup domain,
// with raw Unix seconds used for logs.  When VBAT is present, the STM32F1
// backup domain keeps the LSE oscillator and RTC running while VDD is off.
// STM32F1 backup data registers expose only bits 15:0 (the upper bits are
// reserved).  Keep the markers 16-bit; comparing a 32-bit marker here would
// make the RTC look invalid after every reset and force BDRST/default time.
#define RTC_MAGIC 0xA55AU
#define RTC_LSE_HZ 32768UL
#define RTC_DEFAULT 1767225600UL
#define RTC_TEHRAN_OFFSET 12600L
#define RTC_SYNC_MAGIC 0x5AA5U
bool rtcReady = false;
const char *rtcInitError = "NOT_INITIALIZED";
const char *rtcLastError = "NONE";

static bool rtcWait(volatile uint32_t *reg, uint32_t mask, uint32_t timeout) {
  uint32_t start = millis();
  while (!(*reg & mask)) {
    if (millis() - start >= timeout) return false;
  }
  return true;
}

uint32_t rtcNow() {
  if (!rtcReady) return 0;
  uint16_t h1, h2, l;
  do { h1 = RTC->CNTH; l = RTC->CNTL; h2 = RTC->CNTH; } while (h1 != h2);
  return ((uint32_t)h2 << 16) | l;
}

bool setRTC(uint32_t value) {
  if (!rtcReady) {
    // Keep the original boot failure (for example LSE_FAIL) visible.
    rtcLastError = rtcInitError;
    return false;
  }
  if (!rtcWait(&RTC->CRL, RTC_CRL_RTOFF, 1000)) {
    rtcLastError = "RTOFF_TIMEOUT";
    return false;
  }
  RTC->CRL |= RTC_CRL_CNF;
  RTC->CNTH = value >> 16;
  RTC->CNTL = value;
  RTC->CRL &= ~RTC_CRL_CNF;
  bool ok = rtcWait(&RTC->CRL, RTC_CRL_RTOFF, 1000);
  rtcLastError = ok ? "OK" : "WRITE_TIMEOUT";
  if (ok) BKP->DR2 = RTC_SYNC_MAGIC;
  return ok;
}

bool initRTC() {
  rtcReady = false;
  rtcInitError = "STARTING";
  rtcLastError = "NONE";
  RCC->APB1ENR |= RCC_APB1ENR_PWREN | RCC_APB1ENR_BKPEN;
  PWR->CR |= PWR_CR_DBP;
  const uint32_t rtcSelLSE = RCC_BDCR_RTCSEL_LSE;

  // A firmware update from the old LSI implementation changes RTCSEL. Keep
  // the existing Unix time if the old RTC/backup marker is still valid.
  uint32_t preservedTime = RTC_DEFAULT;
  bool canPreserveTime = (BKP->DR1 == RTC_MAGIC) &&
                         (RCC->BDCR & RCC_BDCR_RTCEN);
  bool preservedSync = canPreserveTime && (BKP->DR2 == RTC_SYNC_MAGIC);
  if (canPreserveTime) {
    uint16_t h1, h2, l;
    do { h1 = RTC->CNTH; l = RTC->CNTL; h2 = RTC->CNTH; } while (h1 != h2);
    preservedTime = ((uint32_t)h2 << 16) | l;
    canPreserveTime = preservedTime >= 1000000000UL;
  }

  bool valid = (BKP->DR1 == RTC_MAGIC) &&
               ((RCC->BDCR & RCC_BDCR_RTCSEL) == rtcSelLSE) &&
               (RCC->BDCR & RCC_BDCR_RTCEN);
  if (!valid) {
    RCC->BDCR |= RCC_BDCR_BDRST;
    delay(2);
    RCC->BDCR &= ~RCC_BDCR_BDRST;

    // The backup-domain reset also clears LSEON, so enable the crystal again
    // after the reset and wait for the hardware ready flag.
    RCC->BDCR &= ~RCC_BDCR_LSEBYP;  // Y2 is a crystal, not an external clock input.
    RCC->BDCR |= RCC_BDCR_LSEON;
    if (!rtcWait(&RCC->BDCR, RCC_BDCR_LSERDY, 10000)) {
      rtcInitError = "LSE_FAIL";
      Serial1.println("RTC LSE FAIL");
      return false;
    }
    RCC->BDCR = (RCC->BDCR & ~RCC_BDCR_RTCSEL) | rtcSelLSE | RCC_BDCR_RTCEN;
    if (!rtcWait(&RTC->CRL, RTC_CRL_RTOFF, 1000)) {
      rtcInitError = "RTOFF_FAIL";
      Serial1.println("RTC RTOFF FAIL");
      return false;
    }
    RTC->CRL |= RTC_CRL_CNF;
    RTC->PRLH = 0;
    RTC->PRLL = (uint16_t)(RTC_LSE_HZ - 1UL);
    uint32_t initialTime = canPreserveTime ? preservedTime : RTC_DEFAULT;
    RTC->CNTH = initialTime >> 16;
    RTC->CNTL = initialTime;
    RTC->CRL &= ~RTC_CRL_CNF;
    if (!rtcWait(&RTC->CRL, RTC_CRL_RTOFF, 1000)) {
      rtcInitError = "WRITE_FAIL";
      Serial1.println("RTC WRITE FAIL");
      return false;
    }
    BKP->DR1 = RTC_MAGIC;
    if (preservedSync && canPreserveTime) BKP->DR2 = RTC_SYNC_MAGIC;
  } else {
    // Keep LSE explicitly enabled for the existing valid backup-domain state.
    RCC->BDCR |= RCC_BDCR_LSEON;
    if (!rtcWait(&RCC->BDCR, RCC_BDCR_LSERDY, 10000)) {
      rtcInitError = "LSE_FAIL";
      Serial1.println("RTC LSE FAIL");
      return false;
    }
  }

  // A retained RTC marker does not prove that the retained prescaler matches
  // this firmware. Repair it without resetting the Unix-seconds counter.
  if ((RTC->PRLH & 0x000FU) != 0 ||
      RTC->PRLL != (uint16_t)(RTC_LSE_HZ - 1UL)) {
    if (!rtcWait(&RTC->CRL, RTC_CRL_RTOFF, 1000)) {
      rtcInitError = "RTOFF_TIMEOUT";
      Serial1.println("RTC PRESCALER WAIT FAIL");
      return false;
    }
    RTC->CRL |= RTC_CRL_CNF;
    RTC->PRLH = 0;
    RTC->PRLL = (uint16_t)(RTC_LSE_HZ - 1UL);
    RTC->CRL &= ~RTC_CRL_CNF;
    if (!rtcWait(&RTC->CRL, RTC_CRL_RTOFF, 1000)) {
      rtcInitError = "PRESCALER_WRITE_FAIL";
      Serial1.println("RTC PRESCALER WRITE FAIL");
      return false;
    }
    Serial1.println("RTC PRESCALER FIXED");
  }
  Serial1.print("RTC PRL=");
  Serial1.print(RTC->PRLH & 0x000FU, HEX);
  Serial1.print(':');
  Serial1.println(RTC->PRLL, HEX);

  RTC->CRL &= ~RTC_CRL_RSF;
  if (!rtcWait(&RTC->CRL, RTC_CRL_RSF, 1000)) {
    rtcInitError = "RSF_FAIL";
    Serial1.println("RTC RSF FAIL");
    return false;
  }
  rtcReady = true;
  rtcInitError = "OK";
  rtcLastError = "NONE";
  return true;
}

// Timestamps are Unix epoch seconds in UTC. GUIDs are stored as 16 raw bytes.
// The record magic is last so an interrupted write is ignored.
enum RelayLogSource : uint8_t {
  LOG_SOURCE_URL = 1,
  LOG_SOURCE_BUTTON = 2,
  LOG_SOURCE_MENU = 3,
  LOG_SOURCE_STARTUP = 4,
  LOG_SOURCE_PHYSICAL_MENU = 5
};

struct RelayLogRecord {
  uint32_t timestamp;
  uint8_t relay;
  uint8_t state;
  uint8_t source;
  uint8_t reserved;
  uint32_t sourceIp;
  uint8_t guid[16];
  uint32_t magic;
};
static_assert(sizeof(RelayLogRecord) == 32, "Relay log record must be 32 bytes");
static_assert(W25_LOG_DATA_OFFSET +
                  W25_LOG_MAX_RECORDS * sizeof(RelayLogRecord) <= W25_LOG_BANK_SIZE,
              "Relay log records must fit in each W25 bank");

struct LegacyRelayLogRecord {
  uint32_t timestamp;
  uint8_t relay;
  uint8_t state;
  uint8_t source;
  uint8_t reserved;
  uint32_t sourceIp;
  uint32_t magic;
};
static_assert(sizeof(LegacyRelayLogRecord) == 16,
              "Legacy relay log record must be 16 bytes");
static_assert(W25_LOG_DATA_OFFSET +
                  W25_LOG_LEGACY_MAX_RECORDS * sizeof(LegacyRelayLogRecord) <=
                    W25_LOG_LEGACY_BANK_SIZE,
              "Legacy relay log records must fit in each old W25 bank");

// New 128-KB banks hold up to 2000 current records. The old 16-KB banks stay
// untouched. Existing 4000-record banks are compacted into the other bank.
struct RelayLogBankHeader {
  uint32_t generation;
  uint32_t reserved1;
  uint32_t reserved2;
  uint32_t magic;
};

static uint32_t logBankAddress(uint8_t bank) {
  return bank ? W25_LOG_BANK1_ADDR : W25_LOG_BANK0_ADDR;
}

static uint32_t legacyLogBankAddress(uint8_t bank) {
  return bank ? W25_LOG_LEGACY_BANK1_ADDR : W25_LOG_LEGACY_BANK0_ADDR;
}

static uint32_t logRecordAddress(uint8_t bank, uint16_t index) {
  return logBankAddress(bank) + W25_LOG_DATA_OFFSET +
         (uint32_t)index * sizeof(RelayLogRecord);
}

static uint32_t legacyLogRecordAddress(uint8_t bank, uint16_t index) {
  return legacyLogBankAddress(bank) + W25_LOG_DATA_OFFSET +
         (uint32_t)index * sizeof(LegacyRelayLogRecord);
}

static bool eraseLogBank(uint8_t bank) {
  uint32_t base = logBankAddress(bank);
  for (uint32_t offset = 0; offset < W25_LOG_BANK_SIZE; offset += 0x1000UL) {
    if (!w25EraseSector(base + offset)) return false;
  }
  return true;
}

static bool writeLogBankHeader(uint8_t bank, uint32_t generation) {
  RelayLogBankHeader header = {generation, sizeof(RelayLogRecord),
                               W25_LOG_MAX_RECORDS, W25_LOG_HEADER_MAGIC};
  return w25WriteBytes(logBankAddress(bank), (const uint8_t *)&header, sizeof(header));
}

static bool scanLogBank(uint8_t bank, uint16_t &count, uint32_t &generation,
                        uint16_t &capacity) {
  RelayLogBankHeader header;
  if (!w25ReadBytes(logBankAddress(bank), (uint8_t *)&header, sizeof(header))) return false;
  if (header.magic != W25_LOG_HEADER_MAGIC ||
      header.reserved1 != sizeof(RelayLogRecord) ||
      (header.reserved2 != W25_LOG_MAX_RECORDS &&
       header.reserved2 != W25_LOG_PREVIOUS_MAX_RECORDS)) return false;

  count = 0;
  generation = header.generation;
  capacity = (uint16_t)header.reserved2;
  RelayLogRecord record;
  while (count < capacity) {
    if (!w25ReadBytes(logRecordAddress(bank, count), (uint8_t *)&record, sizeof(record))) {
      return false;
    }
    if (record.magic != W25_LOG_RECORD_MAGIC) break;
    count++;
  }
  return true;
}

static bool scanLegacyLogBank(uint8_t bank, uint16_t &count,
                              uint32_t &generation) {
  RelayLogBankHeader header;
  if (!w25ReadBytes(legacyLogBankAddress(bank), (uint8_t *)&header, sizeof(header)))
    return false;
  if (header.magic != W25_LOG_LEGACY_HEADER_MAGIC) return false;

  count = 0;
  generation = header.generation;
  LegacyRelayLogRecord record;
  while (count < W25_LOG_LEGACY_MAX_RECORDS) {
    if (!w25ReadBytes(legacyLogRecordAddress(bank, count),
                      (uint8_t *)&record, sizeof(record))) return false;
    if (record.magic != W25_LOG_LEGACY_RECORD_MAGIC) break;
    count++;
  }
  return true;
}

static bool migrateLegacyLogBank(uint8_t legacyBank, uint16_t legacyCount,
                                 uint32_t generation) {
  if (!eraseLogBank(0)) return false;

  LegacyRelayLogRecord legacy;
  for (uint16_t i = 0; i < legacyCount; i++) {
    if (!w25ReadBytes(legacyLogRecordAddress(legacyBank, i),
                      (uint8_t *)&legacy, sizeof(legacy))) return false;

    RelayLogRecord migrated = {};
    migrated.timestamp = legacy.timestamp;
    migrated.relay = legacy.relay;
    migrated.state = legacy.state;
    migrated.source = legacy.source;
    migrated.sourceIp = legacy.sourceIp;
    migrated.magic = W25_LOG_RECORD_MAGIC;
    if (!w25WriteBytes(logRecordAddress(0, i),
                       (const uint8_t *)&migrated, sizeof(migrated))) return false;
  }

  return writeLogBankHeader(0, generation);
}

static bool migrateCurrentLogBank(uint8_t sourceBank, uint16_t sourceCount,
                                  uint32_t generation, uint8_t &targetBank,
                                  uint16_t &targetCount,
                                  uint32_t &targetGeneration) {
  targetBank = sourceBank ^ 1U;
  targetCount = sourceCount > W25_LOG_MAX_RECORDS
                    ? W25_LOG_MAX_RECORDS : sourceCount;
  uint16_t firstSourceIndex = sourceCount - targetCount;
  if (!eraseLogBank(targetBank)) return false;

  RelayLogRecord record;
  for (uint16_t i = 0; i < targetCount; i++) {
    if (!w25ReadBytes(logRecordAddress(sourceBank, firstSourceIndex + i),
                      (uint8_t *)&record, sizeof(record)) ||
        record.magic != W25_LOG_RECORD_MAGIC) return false;
    if (!w25WriteBytes(logRecordAddress(targetBank, i),
                       (const uint8_t *)&record, sizeof(record))) return false;
  }

  targetGeneration = generation + 1;
  return writeLogBankHeader(targetBank, targetGeneration);
}

static RelayLogRecord makeRelayLogRecord(uint32_t timestamp, uint8_t relay,
                                         bool state, uint8_t source,
                                         uint32_t sourceIp,
                                         const RelayGuid &guid) {
  RelayLogRecord record = {};
  record.timestamp = timestamp;
  record.relay = relay;
  record.state = state ? 1 : 0;
  record.source = source;
  record.sourceIp = sourceIp;
  if (guid.present) {
    record.reserved |= LOG_RECORD_GUID_PRESENT;
    for (uint8_t i = 0; i < sizeof(record.guid); i++) record.guid[i] = guid.bytes[i];
  }
  if (guid.invalid) record.reserved |= LOG_RECORD_GUID_INVALID;
  record.magic = W25_LOG_RECORD_MAGIC;
  return record;
}

static void printRelayGuid(Print &out, const uint8_t guid[16]) {
  static const char hex[] = "0123456789abcdef";
  for (uint8_t i = 0; i < 16; i++) {
    if (i == 4 || i == 6 || i == 8 || i == 10) out.print('-');
    out.print(hex[guid[i] >> 4]);
    out.print(hex[guid[i] & 0x0F]);
  }
}

void initRelayLog() {
  if (!w25Ready) return;
  if (W25_LOG_BANK1_ADDR + W25_LOG_BANK_SIZE > w25CapacityBytes) {
    Serial1.println("W25 LOG SPACE FAIL");
    return;
  }

  uint16_t count0 = 0, count1 = 0;
  uint16_t capacity0 = 0, capacity1 = 0;
  uint32_t generation0 = 0, generation1 = 0;
  bool valid0 = scanLogBank(0, count0, generation0, capacity0);
  bool valid1 = scanLogBank(1, count1, generation1, capacity1);

  if (valid0 || valid1) {
    uint8_t sourceBank = valid1 && (!valid0 || generation1 > generation0) ? 1 : 0;
    uint16_t sourceCount = sourceBank ? count1 : count0;
    uint16_t sourceCapacity = sourceBank ? capacity1 : capacity0;
    uint32_t sourceGeneration = sourceBank ? generation1 : generation0;

    if (sourceCapacity != W25_LOG_MAX_RECORDS) {
      uint8_t targetBank = 0;
      uint16_t targetCount = 0;
      uint32_t targetGeneration = 0;
      if (!migrateCurrentLogBank(sourceBank, sourceCount, sourceGeneration,
                                 targetBank, targetCount, targetGeneration)) {
        Serial1.println("W25 LOG CAPACITY MIGRATION FAIL");
        return;
      }
      sourceBank = targetBank;
      sourceCount = targetCount;
      sourceGeneration = targetGeneration;
      Serial1.println("W25 LOG CAPACITY MIGRATED");
    }

    w25LogActiveBank = sourceBank;
    w25LogCount = sourceCount;
    w25LogGeneration = sourceGeneration;
    w25LogNextAddress = logRecordAddress(w25LogActiveBank, w25LogCount);
    w25LogReady = true;
    Serial1.println("W25 LOG READY");
    return;
  }

  uint16_t legacyCount0 = 0, legacyCount1 = 0;
  uint32_t legacyGeneration0 = 0, legacyGeneration1 = 0;
  bool legacyValid0 = scanLegacyLogBank(0, legacyCount0, legacyGeneration0);
  bool legacyValid1 = scanLegacyLogBank(1, legacyCount1, legacyGeneration1);
  if (legacyValid0 || legacyValid1) {
    uint8_t sourceBank = legacyValid1 &&
                         (!legacyValid0 || legacyGeneration1 > legacyGeneration0)
                           ? 1 : 0;
    uint16_t sourceCount = sourceBank ? legacyCount1 : legacyCount0;
    uint32_t sourceGeneration = sourceBank ? legacyGeneration1 : legacyGeneration0;
    if (!migrateLegacyLogBank(sourceBank, sourceCount, sourceGeneration)) {
      Serial1.println("W25 LOG MIGRATION FAIL");
      return;
    }
    w25LogActiveBank = 0;
    w25LogCount = sourceCount;
    w25LogGeneration = sourceGeneration;
    w25LogNextAddress = logRecordAddress(0, sourceCount);
    w25LogReady = true;
    Serial1.println("W25 LOG MIGRATED");
    return;
  }

  // First run of the 32-byte record format. Legacy banks are left intact.
  if (!eraseLogBank(0) || !eraseLogBank(1) || !writeLogBankHeader(0, 1)) {
    return;
  }
  w25LogActiveBank = 0;
  w25LogGeneration = 1;
  w25LogCount = 0;
  w25LogNextAddress = logRecordAddress(0, 0);
  w25LogReady = true;
  Serial1.println("W25 LOG RESET");
}

bool clearRelayLogs() {
  if (!w25Ready || !eraseLogBank(0) || !eraseLogBank(1) ||
      !writeLogBankHeader(0, w25LogGeneration + 1)) return false;
  w25LogActiveBank = 0;
  w25LogGeneration++;
  w25LogCount = 0;
  w25LogNextAddress = logRecordAddress(0, 0);
  w25LogReady = true;
  return true;
}

static bool rotateRelayLog(uint32_t now, uint8_t relay, bool state,
                           uint8_t source, uint32_t sourceIp,
                           const RelayGuid &guid) {
  uint8_t newBank = w25LogActiveBank ^ 1;
  if (!eraseLogBank(newBank)) return false;

  RelayLogRecord record;
  for (uint16_t i = 1; i < W25_LOG_MAX_RECORDS; i++) {
    if (!w25ReadBytes(logRecordAddress(w25LogActiveBank, i),
                      (uint8_t *)&record, sizeof(record))) return false;
    if (record.magic != W25_LOG_RECORD_MAGIC) return false;
    if (!w25WriteBytes(logRecordAddress(newBank, i - 1),
                       (const uint8_t *)&record, sizeof(record))) return false;
  }

  RelayLogRecord newest = makeRelayLogRecord(now, relay, state, source,
                                             sourceIp, guid);
  if (!w25WriteBytes(logRecordAddress(newBank, W25_LOG_MAX_RECORDS - 1),
                     (const uint8_t *)&newest, sizeof(newest))) return false;
  if (!writeLogBankHeader(newBank, w25LogGeneration + 1)) return false;

  w25LogActiveBank = newBank;
  w25LogGeneration++;
  w25LogCount = W25_LOG_MAX_RECORDS;
  w25LogNextAddress = logRecordAddress(newBank, W25_LOG_MAX_RECORDS);
  return true;
}

void logRelayChange(uint8_t relay, bool state, uint8_t source, uint32_t sourceIp,
                    const RelayGuid &guid) {
  if (startTimeNeedsSync) {
    if (pendingRelayCount < PENDING_LOG_MAX) {
      uint8_t index = pendingRelayCount++;
      pendingRelay[index] = relay;
      pendingState[index] = state ? 1 : 0;
      pendingSource[index] = source;
      pendingSourceIp[index] = sourceIp;
      pendingGuidPresent[index] = guid.present;
      pendingGuidInvalid[index] = guid.invalid;
      for (uint8_t i = 0; i < 16; i++) pendingGuid[index][i] = guid.bytes[i];
    } else {
      Serial1.println("RELAY LOG WAIT QUEUE FULL");
    }
    return;
  }
  uint32_t now = rtcNow();
  if (!w25LogReady || now == 0) {
    Serial1.println("RELAY LOG SKIP");
    return;
  }

  if (w25LogCount >= W25_LOG_MAX_RECORDS) {
    if (!rotateRelayLog(now, relay, state, source, sourceIp, guid)) {
      Serial1.println("RELAY LOG ROTATE FAIL");
      return;
    }
  } else {
    RelayLogRecord record = makeRelayLogRecord(now, relay, state, source,
                                               sourceIp, guid);
    if (!w25WriteBytes(w25LogNextAddress, (const uint8_t *)&record, sizeof(record))) {
      Serial1.println("RELAY LOG WRITE FAIL");
      return;
    }
    w25LogCount++;
    w25LogNextAddress = logRecordAddress(w25LogActiveBank, w25LogCount);
  }

  Serial1.print("RELAY ");
  Serial1.print(relay);
  Serial1.print("=");
  Serial1.print(state ? 1 : 0);
  Serial1.print(" RTC=");
  Serial1.print(now);
  Serial1.print(" SRC=");
  Serial1.print(source);
  Serial1.print(" IP=");
  printPackedIP(Serial1, sourceIp);
  Serial1.print(" GUID=");
  if (guid.invalid) Serial1.print("INVALID ID");
  else if (guid.present) printRelayGuid(Serial1, guid.bytes);
  else Serial1.print("-");
  Serial1.println();
}

void flushPendingRelayLogs() {
  for (uint8_t i = 0; i < pendingRelayCount; i++) {
    RelayGuid guid = NO_RELAY_GUID;
    guid.present = pendingGuidPresent[i];
    guid.invalid = pendingGuidInvalid[i];
    for (uint8_t j = 0; j < 16; j++) guid.bytes[j] = pendingGuid[i][j];
    logRelayChange(pendingRelay[i], pendingState[i], pendingSource[i],
                   pendingSourceIp[i], guid);
  }
  pendingRelayCount = 0;
}

bool loadSecureMode() {
  return EEPROM.read(EEPROM_SECURE_ADDR) == 1;
  }

bool loadRemoteEnabled() {
  byte stored = EEPROM.read(EEPROM_REMOTE_ADDR);
  // A new EEPROM reads as 0xFF; keep the remote enabled by default.
  return stored == 0xFF || stored == 1;
}

void saveRemoteEnabled(bool enabled) {
  EEPROM.write(EEPROM_REMOTE_ADDR, enabled ? 1 : 0);
}

static uint8_t calculateBatteryPercent(uint32_t millivolts) {
  if (millivolts <= BATTERY_EMPTY_MV) return 0;
  if (millivolts >= BATTERY_FULL_MV) return 100;
  return (uint8_t)(((millivolts - BATTERY_EMPTY_MV) * 100UL) /
                   (BATTERY_FULL_MV - BATTERY_EMPTY_MV));
}

void updateBatteryChargerStatus() {
  // TP4056 CHRG/STDBY are open-drain, active LOW outputs.  With only the
  // capacitor on BAT (and no cell), some TP4056 variants can pull STDBY low
  // and look like a full battery.  Sample CHRG frequently so its no-cell
  // pulse can invalidate the false FULL indication.
  unsigned long now = millis();
  if (batteryStatusInitialized &&
      now - batteryStatusLastSample < BATTERY_STATUS_SAMPLE_MS) {
    return;
  }
  batteryStatusLastSample = now;

  bool chrgLow = (digitalRead(BATTERY_CHRG_PIN) == LOW);
  bool stdbyLow = (digitalRead(BATTERY_STDBY_PIN) == LOW);

  if (!batteryStatusInitialized) {
    batteryStatusInitialized = true;
    batteryLastChrgLow = chrgLow;
    batteryFullCandidateSince = now;
  } else if (stdbyLow && chrgLow != batteryLastChrgLow) {
    // A CHRG transition while STDBY is active is the no-cell/capacitor
    // indication described by the TP4056 status table.
    batteryNoCellPulseSeen = true;
  }
  batteryLastChrgLow = chrgLow;

  if (!stdbyLow) {
    // CHRG low + STDBY high: genuine charging.  Both high means no battery.
    batteryFullCandidateSince = now;
    batteryNoCellPulseSeen = false;
    batteryCharging = chrgLow;
    batteryFull = false;
    batteryPresent = chrgLow;
    return;
  }

  // STDBY low may be genuine charge-complete or the no-cell capacitor case.
  batteryCharging = false;
  if (chrgLow) {
    batteryFull = false;
    batteryPresent = false;
    return;
  }

  // Require a stable CHRG-high period before accepting charge-complete.
  if (batteryNoCellPulseSeen ||
      now - batteryFullCandidateSince < BATTERY_FULL_CONFIRM_MS) {
    batteryFull = false;
    batteryPresent = false;
  } else {
    batteryFull = true;
    batteryPresent = true;
  }
}

void updateBattery() {
  unsigned long now = millis();
  bool oldCharging = batteryCharging;
  bool oldFull = batteryFull;
  bool oldPresent = batteryPresent;
  updateBatteryChargerStatus();

  if (oledReady && !menuActive &&
      (oldCharging != batteryCharging || oldFull != batteryFull ||
       oldPresent != batteryPresent)) {
    updateOLED();
  }

  if (batteryInitialized && now - batteryLastRead < BATTERY_READ_INTERVAL_MS) {
    return;
  }
  batteryInitialized = true;
  batteryLastRead = now;

#if BATTERY_ADC_AVAILABLE
  uint32_t total = 0;
  for (uint8_t i = 0; i < 8; i++) total += analogRead(BATTERY_ADC_PIN);
  batteryRaw = (uint16_t)(total / 8UL);

  uint32_t adcMillivolts =
      ((uint32_t)batteryRaw * BATTERY_ADC_VREF_MV + BATTERY_ADC_MAX / 2UL) /
      BATTERY_ADC_MAX;
  batteryMilliVolts =
      (adcMillivolts * (BATTERY_DIVIDER_TOP_OHMS +
                        BATTERY_DIVIDER_BOTTOM_OHMS)) /
      BATTERY_DIVIDER_BOTTOM_OHMS;
  batteryPercent = calculateBatteryPercent(batteryMilliVolts);
#else
  // Do not call analogRead(PA8): on the F103 core, PA8 is not an ADC input.
  batteryRaw = 0;
  batteryMilliVolts = 0;
  batteryPercent = 0;
#endif
  if (menuActive && menuScreen == MENU_BATTERY) menuNeedsRedraw = true;
}

void markNetworkActivity() {
  networkActivityUntil = millis() + NETWORK_ACTIVITY_HOLD_MS;
}

void updateNetworkStatus() {
  unsigned long now = millis();
  if (now - networkLastStatusCheck < NETWORK_STATUS_INTERVAL_MS) {
    return;
  }
  networkLastStatusCheck = now;

  bool hardwarePresent = (Ethernet.hardwareStatus() != EthernetNoHardware);
  EthernetLinkStatus linkStatus = hardwarePresent ? Ethernet.linkStatus() : Unknown;
  int8_t linkState = hardwarePresent ? (int8_t)linkStatus : -1;
  if (linkState != networkLastLoggedLink) {
    Serial1.print(F("W5500 LINK="));
    if (!hardwarePresent) Serial1.println(F("NO CHIP"));
    else if (linkStatus == LinkON) Serial1.println(F("UP"));
    else if (linkStatus == LinkOFF) Serial1.println(F("DOWN"));
    else Serial1.println(F("UNKNOWN"));
    networkLastLoggedLink = linkState;
  }
  bool linkUp = hardwarePresent && (linkStatus == LinkON);
  bool activity = ((int32_t)(networkActivityUntil - now) > 0);
  NetworkIconState nextState = NETWORK_UNPLUGGED;
  if (linkUp) {
    nextState = activity ? NETWORK_ACTIVE : NETWORK_PLUGGED;
  }

  if (nextState != networkIconState) {
    networkIconState = nextState;
    if (oledReady && !menuActive) updateOLED();
  }
}

bool resetW5500() {
  // The schematic provides a physical active-LOW reset on PA2 (Fib-RST).
  // Use it on startup and whenever the network configuration changes.
  digitalWrite(W5500_RST, LOW);
  delay(10);
  digitalWrite(W5500_RST, HIGH);
  delay(100);

  // W5100Class is the API name used by the Arduino Ethernet library for
  // W5100/W5200/W5500.  The MR reset bit clears the chip state; Ethernet.begin
  // writes the MAC/IP configuration again immediately afterwards.
  if (W5100.getChip() == 0 && !W5100.init()) {
    Serial1.println(F("W5500 INIT FAIL"));
    return false;
  }

  W5100.writeMR(0x80);
  for (uint8_t i = 0; i < 30; i++) {
    delay(1);
    if (W5100.readMR() == 0) {
      Serial1.println(F("W5500 RESET OK"));
      // Read the PHY configuration for diagnostics while preserving the
      // previous firmware's hardware-PMODE startup protocol.
      Serial1.print(F("W5500 PHYCFGR=0x"));
      Serial1.println(W5100.readPHYCFGR_W5500(), HEX);
      return true;
    }
  }
  Serial1.println(F("W5500 RESET FAIL"));
  return false;
}

String getParam(String req, String key) {
    int start = req.indexOf(key);
    if (start == -1) return "";

    start += key.length();

    int end = req.indexOf('&', start);
    if (end == -1) end = req.indexOf(' ', start);
    if (end == -1) end = req.length();

    return req.substring(start, end);
    }

static bool requestUrlMatches(const String &request, const String &path) {
  if (!request.startsWith("GET ") || !request.startsWith(path, 4)) return false;
  char next = request.charAt(4 + path.length());
  return next == ' ' || next == '?' || next == '&';
}

static int8_t relayGuidHexValue(char c) {
  if (c >= '0' && c <= '9') return (int8_t)(c - '0');
  if (c >= 'a' && c <= 'f') return (int8_t)(c - 'a' + 10);
  if (c >= 'A' && c <= 'F') return (int8_t)(c - 'A' + 10);
  return -1;
}

static String decodeFormUrlEncoded(const String &value) {
  String decoded;
  decoded.reserve(value.length());
  for (unsigned int i = 0; i < value.length(); i++) {
    char c = value.charAt(i);
    if (c == '+') {
      decoded += ' ';
    } else if (c == '%' && i + 2 < value.length()) {
      int8_t high = relayGuidHexValue(value.charAt(i + 1));
      int8_t low = relayGuidHexValue(value.charAt(i + 2));
      if (high >= 0 && low >= 0) {
        decoded += (char)((high << 4) | low);
        i += 2;
      } else {
        decoded += c;
      }
    } else {
      decoded += c;
    }
  }
  return decoded;
}

static void parseRelayGuid(const String &request, RelayGuid &guid) {
  guid = NO_RELAY_GUID;
  String raw = getParam(request, "guid=");
  if (raw.length() == 0) return;
  guid.invalid = true;

  bool canonical = raw.length() == 36;
  if (!canonical && raw.length() != 32) return;

  uint8_t nibbleCount = 0;
  for (uint8_t i = 0; i < raw.length(); i++) {
    char c = raw.charAt(i);
    bool hyphenPosition = i == 8 || i == 13 || i == 18 || i == 23;
    if (canonical && hyphenPosition) {
      if (c != '-') return;
      continue;
    }
    if (c == '-') return;
    int8_t value = relayGuidHexValue(c);
    if (value < 0 || nibbleCount >= 32) return;
    if ((nibbleCount & 1U) == 0)
      guid.bytes[nibbleCount >> 1] = (uint8_t)(value << 4);
    else
      guid.bytes[nibbleCount >> 1] |= (uint8_t)value;
    nibbleCount++;
  }
  if (nibbleCount != 32) return;
  guid.present = true;
  guid.invalid = false;
}

String readStringFromEEPROM(int addr) {
  char data[40];
  int len = 0;

  for (int i = 0; i < 39; i++) {
    byte k = EEPROM.read(addr + i);

    if (k == 0xFF || k == '\0') break;

    data[len++] = k;
  }

  data[len] = '\0';
  return String(data);
  }
bool checkLogin(String user, String pass) {

  String savedUser = readStringFromEEPROM(EEPROM_USER);
  String savedPass = readStringFromEEPROM(EEPROM_PASS);

  if (user == "maxa" && pass == "maxa") return false;
  return user == savedUser && pass == savedPass;
  }
void initLoginEEPROM() {

  // اگر خالی بود (0xFF یعنی EEPROM نو)
  bool empty = EEPROM.read(EEPROM_USER) == 0xFF;
  bool oldMaxaPair = !empty &&
                     readStringFromEEPROM(EEPROM_USER) == "maxa" &&
                     readStringFromEEPROM(EEPROM_PASS) == "maxa";
  bool oldDefault = !empty &&
                    readStringFromEEPROM(EEPROM_USER) == "admin" &&
                    readStringFromEEPROM(EEPROM_PASS) == "maxa123";
  if (empty || oldDefault || oldMaxaPair) {

    String defUser = "admin";
    String defPass = "admin";

    // ذخیره یوزر
    for (int i = 0; i < defUser.length(); i++) {
      EEPROM.write(EEPROM_USER + i, defUser[i]);
    }
    EEPROM.write(EEPROM_USER + defUser.length(), '\0');

    // ذخیره پسورد
    for (int i = 0; i < defPass.length(); i++) {
      EEPROM.write(EEPROM_PASS + i, defPass[i]);
    }
    EEPROM.write(EEPROM_PASS + defPass.length(), '\0');
  }
  }

static bool jalaliLeapYear(int year) {
  int r = year % 33;
  if (r < 0) r += 33;
  return r == 1 || r == 5 || r == 9 || r == 13 ||
         r == 17 || r == 22 || r == 26 || r == 30;
}

static bool jalaliToGregorian(int jy, int jm, int jd,
                              int &gy, int &gm, int &gd) {
  if (jy < 1200 || jy > 1600 || jm < 1 || jm > 12) return false;
  int maxDay = jm <= 6 ? 31 : (jm <= 11 ? 30 : (jalaliLeapYear(jy) ? 30 : 29));
  if (jd < 1 || jd > maxDay) return false;

  int j = jy - 979;
  int days = 365 * j + (j / 33) * 8 + ((j % 33) + 3) / 4;
  days += jm <= 6 ? (jm - 1) * 31 : (jm - 7) * 30 + 186;
  days += jd - 1 + 79;

  gy = 1600 + 400 * (days / 146097);
  days %= 146097;
  if (days >= 36525) {
    days--;
    gy += 100 * (days / 36524);
    days %= 36524;
    if (days >= 365) days++;
  }
  gy += 4 * (days / 1461);
  days %= 1461;
  if (days >= 366) {
    days--;
    gy += days / 365;
    days %= 365;
  }
  static const uint8_t gregorianMonthDays[] =
    {31,28,31,30,31,30,31,31,30,31,30,31};
  gm = 1;
  bool gregorianLeap = (gy % 4 == 0 && (gy % 100 != 0 || gy % 400 == 0));
  while (gm <= 12) {
    int monthDays = gregorianMonthDays[gm - 1];
    if (gm == 2 && gregorianLeap) monthDays++;
    if (days < monthDays) break;
    days -= monthDays;
    gm++;
  }
  if (gm > 12) return false;
  gd = days + 1;
  return true;
}

static bool makeUnixUTC(int year, int month, int day,
                        int hour, int minute, int second,
                        int32_t localOffset, uint32_t &value) {
  if (year < 1970 || year > 2106 || month < 1 || month > 12 ||
      hour < 0 || hour > 23 || minute < 0 || minute > 59 ||
      second < 0 || second > 59) return false;

  static const uint8_t daysInMonth[] =
    {31,28,31,30,31,30,31,31,30,31,30,31};
  bool leap = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
  int maxDay = daysInMonth[month - 1] + (month == 2 && leap ? 1 : 0);
  if (day < 1 || day > maxDay) return false;

  int64_t days = 0;
  for (int y = 1970; y < year; y++)
    days += (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) ? 366 : 365;
  for (int m = 1; m < month; m++) {
    days += daysInMonth[m - 1];
    if (m == 2 && leap) days++;
  }
  days += day - 1;

  int64_t seconds = days * 86400LL + hour * 3600L + minute * 60L + second;
  seconds -= localOffset;
  if (seconds < 1000000000LL || seconds > 4294967295LL) return false;
  value = (uint32_t)seconds;
  return true;
}

bool parseManualRTC(String req, uint32_t &value) {
  String mode = getParam(req, "mode=");
  if (mode != "utc" && mode != "tehran") return false;

  int year = getParam(req, "y=").toInt();
  int month = getParam(req, "mo=").toInt();
  int day = getParam(req, "d=").toInt();
  int hour = getParam(req, "h=").toInt();
  int minute = getParam(req, "mi=").toInt();
  int second = getParam(req, "s=").toInt();

  if (mode == "tehran") {
    int gy, gm, gd;
    if (!jalaliToGregorian(year, month, day, gy, gm, gd)) return false;
    return makeUnixUTC(gy, gm, gd, hour, minute, second, RTC_TEHRAN_OFFSET, value);
  }
  return makeUnixUTC(year, month, day, hour, minute, second, 0, value);
}

void saveSecureMode(bool mode) {
  EEPROM.write(EEPROM_SECURE_ADDR, mode ? 1 : 0);
  }
void serveW25Page(EthernetClient &client, uint8_t page) {
  if (!w25WebValid || page >= W25_WEB_ASSET_COUNT ||
      w25WebHeader.assets[page].length == 0) {
    client.println("HTTP/1.1 503 Service Unavailable");
    client.println("Connection: close");
    client.println();
    client.println("W25 WEB PAGE NOT READY");
    client.stop();
    return;
  }

  const W25WebAsset &asset = w25WebHeader.assets[page];
  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: text/html; charset=utf-8");
  client.print("Content-Length: ");
  client.println(asset.length);
  client.println("Connection: close");
  client.println();

  uint8_t buffer[64];
  uint32_t address = asset.address;
  uint32_t remaining = asset.length;
  while (remaining) {
    uint16_t chunk = remaining > sizeof(buffer) ? sizeof(buffer) : (uint16_t)remaining;
    if (!w25ReadBytes(address, buffer, chunk)) break;
    client.write(buffer, chunk);
    address += chunk;
    remaining -= chunk;
  }
  client.stop();
}

void showHomePage(EthernetClient &client) {
  serveW25Page(client, W25_PAGE_HOME);
}

void showRelayLogsPage(EthernetClient &client) {
  serveW25Page(client, W25_PAGE_LOGS);
}

void showRTCPage(EthernetClient &client) {
  serveW25Page(client, W25_PAGE_RTC);
}

void showLoginPage(EthernetClient &client) {
  serveW25Page(client, W25_PAGE_LOGIN);
}


void printPackedIP(Print &out, uint32_t value) {
  out.print((value >> 24) & 0xFF);
  out.print('.');
  out.print((value >> 16) & 0xFF);
  out.print('.');
  out.print((value >> 8) & 0xFF);
  out.print('.');
  out.print(value & 0xFF);
}

static uint32_t parseLogQueryNumber(const String &request, const char *key,
                                    uint32_t fallback, uint32_t maximum,
                                    bool &provided) {
  String raw = getParam(request, String(key));
  provided = raw.length() > 0;
  if (!provided) return fallback;

  uint32_t value = 0;
  for (unsigned int i = 0; i < raw.length(); i++) {
    char c = raw.charAt(i);
    if (c < '0' || c > '9') return fallback;
    uint8_t digit = (uint8_t)(c - '0');
    if (value > (0xFFFFFFFFUL - digit) / 10UL) return maximum;
    value = value * 10UL + digit;
  }
  return value > maximum ? maximum : value;
}

void serveRelayLogsData(EthernetClient &client, const String &request) {
  uint32_t currentCount = w25LogReady ? w25LogCount : 0;
  bool hasSnapshot = false;
  uint32_t requestedSnapshot = parseLogQueryNumber(
      request, "snapshot=", currentCount, currentCount, hasSnapshot);
  uint32_t snapshot = hasSnapshot ? requestedSnapshot : currentCount;

  bool hasGeneration = false;
  uint32_t requestedGeneration = parseLogQueryNumber(
      request, "generation=", w25LogGeneration, 0xFFFFFFFFUL, hasGeneration);
  if (hasGeneration && requestedGeneration != w25LogGeneration) {
    client.println("HTTP/1.1 409 Conflict");
    client.println("Content-Type: application/json; charset=utf-8");
    client.println("Cache-Control: no-store");
    client.println("Connection: close");
    client.println();
    client.println("{\"reset\":true}");
    client.stop();
    return;
  }

  bool hasOffset = false;
  uint32_t offset = parseLogQueryNumber(
      request, "offset=", 0, snapshot, hasOffset);
  bool hasLimit = false;
  uint32_t limit = parseLogQueryNumber(
      request, "limit=", W25_LOG_DEFAULT_PAGE_SIZE,
      W25_LOG_MAX_RECORDS, hasLimit);
  if (limit == 0) limit = W25_LOG_DEFAULT_PAGE_SIZE;

  uint32_t remaining = snapshot - offset;
  uint32_t recordsToRead = remaining < limit ? remaining : limit;
  uint32_t firstIndex = snapshot - offset;

  RelayLogRecord pageRecords[W25_LOG_READ_CHUNK];

  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: application/json; charset=utf-8");
  client.println("Cache-Control: no-store");
  client.println("Connection: close");
  client.println();
  client.print("{\"count\":");
  client.print(currentCount);
  client.print(",\"snapshot\":");
  client.print(snapshot);
  client.print(",\"generation\":");
  client.print(w25LogGeneration);
  client.print(",\"offset\":");
  client.print(offset);
  client.print(",\"start\":");
  client.print(deviceStartTime);
  client.print(",\"items\":[");

  bool first = true;
  uint32_t sent = 0;
  while (sent < recordsToRead) {
    uint32_t chunkCount = recordsToRead - sent;
    if (chunkCount > W25_LOG_READ_CHUNK) chunkCount = W25_LOG_READ_CHUNK;
    uint32_t newestIndex = firstIndex - 1 - sent;
    uint16_t oldestIndex = (uint16_t)(newestIndex - chunkCount + 1);
    if (!w25ReadBytes(logRecordAddress(w25LogActiveBank, oldestIndex),
                      (uint8_t *)pageRecords,
                      (uint16_t)(chunkCount * sizeof(RelayLogRecord)))) break;

    for (uint32_t i = 0; i < chunkCount; i++) {
      uint16_t index = (uint16_t)(newestIndex - i);
      RelayLogRecord &record = pageRecords[chunkCount - 1 - i];
      if (!first) client.print(",");
      first = false;
      client.print("{\"id\":");
      client.print((uint16_t)(index + 1));
      client.print(",\"relay\":");
      client.print(record.relay);
      client.print(",\"state\":");
      client.print(record.state ? 1 : 0);
      client.print(",\"src\":");
      client.print(record.source);
      client.print(",\"ip\":\"");
      if (record.sourceIp) printPackedIP(client, record.sourceIp);
      client.print("\"");
      client.print(",\"guid\":\"");
      if (record.reserved & LOG_RECORD_GUID_INVALID)
        client.print("INVALID ID");
      else if (record.reserved & LOG_RECORD_GUID_PRESENT)
        printRelayGuid(client, record.guid);
      client.print("\"");
      client.print(",\"ts\":");
      client.print(record.timestamp);
      client.print("}");
      sent++;
    }
  }
  client.print("],\"hasMore\":");
  client.print(offset + sent < snapshot ? "true" : "false");
  client.println("}");
  client.stop();
}

void applyNetwork() {
  Ethernet.init(W5500_CS);
  resetW5500();
  delay(20);
  // Ethernet.begin(mac, ip, dns, gateway, subnet): use the gateway as DNS too.
  Ethernet.begin(mac, ip, gateway, gateway, subnet);
  delay(20);
  // A W5500 reset closes its sockets, so reopen the HTTP listener every time.
  server.begin();
}

void printNetworkSerial() {
  Serial1.print("NET IP=");
  Serial1.print(ip);
  Serial1.print(" SUB=");
  Serial1.print(subnet);
  Serial1.print(" GW=");
  Serial1.println(gateway);
}

void initEEPROMDefaultIP() {
    IPAddress defaultIP(192,168,1,3);
    IPAddress defaultSubnet(255,255,255,0);
    IPAddress defaultGateway(192,168,1,1);

    byte test = EEPROM.read(0);

    if (test == 0xFF || test == 0x00) {

      for (int i = 0; i < 4; i++) {
        EEPROM.write(EEPROM_IP + i, defaultIP[i]);
        EEPROM.write(EEPROM_SUBNET + i, defaultSubnet[i]);
        EEPROM.write(EEPROM_GATEWAY + i, defaultGateway[i]);
      }

      // ❌ NO commit here
    }
  }
  // ===== ذخیره IP به EEPROM =====
  void saveIPAddressToEEPROM(int startAddr, IPAddress ipAddr) {
  for (int i = 0; i < 4; i++) {
  EEPROM.write(startAddr + i, ipAddr[i]);
  }
  }

  // ===== خواندن IP از EEPROM =====
  IPAddress readIPAddressFromEEPROM(int startAddr) {
  byte b[4];
  for (int i = 0; i < 4; i++) {
  b[i] = EEPROM.read(startAddr + i);
  }
  return IPAddress(b[0], b[1], b[2], b[3]);
  }

uint32_t packIPAddress(const IPAddress &address) {
  return ((uint32_t)address[0] << 24) |
         ((uint32_t)address[1] << 16) |
         ((uint32_t)address[2] << 8) |
         address[3];
}

void clearWebSession() {
  webSessionOwnerIp = 0;
  webSessionCreatedAt = 0;
}

bool webSessionValid(uint32_t clientIp) {
  if (webSessionOwnerIp == 0 ||
      millis() - webSessionCreatedAt >= WEB_SESSION_TIMEOUT_MS) {
    clearWebSession();
    return false;
  }
  return clientIp != 0 && clientIp == webSessionOwnerIp;
}

void setRelayState(uint8_t relay, bool state, uint8_t source, uint32_t sourceIp,
                   const RelayGuid &guid) {
  bool oldState;

  if (relay == 1) {
    oldState = relay1State;
    relay1State = state;
    digitalWrite(RELAY1, state ? LOW : HIGH);
  } else if (relay == 2) {
    oldState = relay2State;
    relay2State = state;
    digitalWrite(RELAY2, state ? LOW : HIGH);
  } else {
    return;
  }

  if (oldState != state || guid.invalid)
    logRelayChange(relay, state, source, sourceIp, guid);
  refreshOLEDForStateChange();
}

void toggleRelay(int relay) {
  if (relay == 1) setRelayState(1, !relay1State, LOG_SOURCE_BUTTON, 0, NO_RELAY_GUID);
  if (relay == 2) setRelayState(2, !relay2State, LOG_SOURCE_BUTTON, 0, NO_RELAY_GUID);
}

void logStartupRelayStates() {
  if (!w25LogReady) return;
  logRelayChange(1, false, LOG_SOURCE_STARTUP, 0, NO_RELAY_GUID);
  logRelayChange(2, false, LOG_SOURCE_STARTUP, 0, NO_RELAY_GUID);
}

static void drawBatteryStatusIcon() {
    const int x = 4;
    const int y = 1;

    if (batteryCharging) {
      // Charging: show only a small lightning mark.
      display.drawLine(x + 5, y + 2, x + 2, y + 6, SSD1306_WHITE);
      display.drawLine(x + 2, y + 6, x + 5, y + 6, SSD1306_WHITE);
      display.drawLine(x + 5, y + 6, x + 3, y + 10, SSD1306_WHITE);
      return;
    }

    // Small vertical battery outline and top terminal.
    display.drawRect(x, y + 2, 8, 10, SSD1306_WHITE);
    display.fillRect(x + 2, y, 4, 2, SSD1306_WHITE);

    if (batteryFull) {
      // Filled body: full charge.
      display.fillRect(x + 2, y + 4, 4, 6, SSD1306_WHITE);
    } else {
      // Empty/absent or unknown battery.
      display.drawLine(x + 2, y + 4, x + 5, y + 9, SSD1306_WHITE);
      display.drawLine(x + 5, y + 4, x + 2, y + 9, SSD1306_WHITE);
    }
}

static void drawSecureStatusIcon() {
  const int x = 94;
  const int y = 0;
  const unsigned char lock_bmp[] PROGMEM = {
    0b00011000,
    0b00111100,
    0b00100100,
    0b00111100,
    0b00011000,
    0b00011000,
    0b00111000,
    0b00010000
  };

  // Keep the previous SECURE bitmap; only its position moved beside the
  // network icon.  As before, it is visible when secure mode is enabled.
  if (secureMode) {
    display.drawBitmap(x, y, lock_bmp, 8, 8, SSD1306_WHITE);
  }
}

static void drawNetworkStatusIcon() {
  const int x = 112;
  const int y = 1;

  // Compact monitor icon for all network states.
  display.drawRect(x, y, 11, 8, SSD1306_WHITE);
  display.drawLine(x + 3, y + 10, x + 7, y + 10, SSD1306_WHITE);
  display.drawLine(x + 5, y + 8, x + 5, y + 10, SSD1306_WHITE);

  if (networkIconState == NETWORK_UNPLUGGED) {
    // UNPLUG: X inside the monitor screen.
    display.drawLine(x + 2, y + 2, x + 8, y + 6, SSD1306_WHITE);
    display.drawLine(x + 8, y + 2, x + 2, y + 6, SSD1306_WHITE);
  } else if (networkIconState == NETWORK_ACTIVE) {
    // ACT: fill the monitor screen while data is being received.
    display.fillRect(x + 2, y + 2, 7, 4, SSD1306_WHITE);
  }
}

static void drawHeaderTitle() {
  // Slightly larger-looking bold title that still fits between the icons.
  display.setTextSize(1);
  display.setCursor(24, 0);
  display.print("Maxa Relay");
  display.setCursor(25, 0);
  display.print("Maxa Relay");
  display.setCursor(24, 1);
  display.print("Maxa Relay");
}

void updateOLED() {
  display.clearDisplay();
  display.setTextSize(1); // سایز متن کوچک برای 3 خط
  display.setTextColor(SSD1306_WHITE);

  // خط اول: عنوان
  drawBatteryStatusIcon();
  drawHeaderTitle();
  drawSecureStatusIcon();
  drawNetworkStatusIcon();

  // خط دوم: IP
  display.setCursor(0,30); // 10 پیکسل پایین‌تر برای خط دوم
  display.print("IP:  ");
  display.print(ip);

  // خط سوم: وضعیت رله‌ها
  display.setCursor(0,50); // 20 پیکسل پایین‌تر برای خط سوم
  display.print("R1:  ");
  display.print(relay1State ? "ON" : "OFF");
  display.print("   R2:  ");
  display.print(relay2State ? "ON" : "OFF");

  

  display.display();}

// State changes from the web, remote, or a relay action must not close or
// replace an OLED menu that the user is currently operating.
static void refreshOLEDForStateChange() {
  if (menuActive) menuNeedsRedraw = true;
  else updateOLED();
}

// ===== LCD menu helpers =====
static uint8_t lcdMenuItemCount(MenuScreen screen) {
  switch (screen) {
    case MENU_MAIN: return 6;
    case MENU_RELAY: return 3;
    case MENU_NETWORK: return 3;
    case MENU_RESET: return 5;
    case MENU_REMOTE: return 2;
    case MENU_BATTERY: return 1;
    default: return 0;
  }
}

static void lcdMenuTitle(MenuScreen screen) {
  switch (screen) {
    case MENU_MAIN: display.print(F("MENU")); break;
    case MENU_RELAY: display.print(F("RELAY & SECURITY")); break;
    case MENU_NETWORK: display.print(F("NETWORK")); break;
    case MENU_RESET: display.print(F("RESET")); break;
    case MENU_REMOTE: display.print(F("REMOTE")); break;
    case MENU_BATTERY: display.print(F("BATTERY")); break;
    default: display.print(F("MENU")); break;
  }
}

static void lcdMenuItem(MenuScreen screen, uint8_t item) {
  switch (screen) {
    case MENU_MAIN:
      if (item == 0) display.print(F("RELAY & SECURITY"));
      else if (item == 1) display.print(F("NETWORK"));
      else if (item == 2) display.print(F("RESET"));
      else if (item == 3) display.print(F("REMOTE"));
      else if (item == 4) display.print(F("BATTERY"));
      else display.print(F("LOGS"));
      break;

    case MENU_RELAY:
      if (item == 0) { display.print(F("RELAY 1 ")); display.print(relay1State ? F("ON") : F("OFF")); }
      else if (item == 1) { display.print(F("RELAY 2 ")); display.print(relay2State ? F("ON") : F("OFF")); }
      else { display.print(F("SECURITY ")); display.print(secureMode ? F("ON") : F("OFF")); }
      break;

    case MENU_NETWORK:
      if (item == 0) { display.print(F("IP ")); display.print(ip); }
      else if (item == 1) { display.print(F("GATEWAY ")); display.print(gateway); }
      else { display.print(F("SUBNET ")); display.print(subnet); }
      break;

    case MENU_RESET:
      if (item == 0) display.print(F("REBOOT"));
      else if (item == 1) display.print(F("CLEAR LOGS"));
      else if (item == 2) display.print(F("RESET NETWORK"));
      else if (item == 3) display.print(F("RESET ADMIN"));
      else display.print(F("CLEAR ALL REMOTES"));
      break;

    case MENU_REMOTE:
      if (item == 0) {
        display.print(F("REMOTE "));
        display.print(remoteEnabled ? F("ON") : F("OFF"));
      } else {
        display.print(F("PAIR / LEARN"));
      }
      break;

    case MENU_BATTERY:
      display.print(F("VIEW STATUS"));
      break;

    default:
      break;
  }
}

static void drawLCDMenuList() {
  uint8_t count = lcdMenuItemCount(menuScreen);
  uint8_t first = menuIndex >= MENU_VISIBLE_ITEMS ? menuIndex - (MENU_VISIBLE_ITEMS - 1) : 0;

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, MENU_TOP_Y);
  lcdMenuTitle(menuScreen);

  for (uint8_t row = 0; row < MENU_VISIBLE_ITEMS; row++) {
    uint8_t item = first + row;
    if (item >= count) break;
    display.setCursor(MENU_ITEM_X, MENU_ITEM_Y + row * MENU_ITEM_STEP);
    lcdMenuItem(menuScreen, item);
    if (item == menuIndex) {
      display.setCursor(0, MENU_ITEM_Y + row * MENU_ITEM_STEP);
      display.print('>');
    }
  }
  display.display();
}

static void lcdMenuFieldTitle(uint8_t field) {
  if (field == 0) display.print(F("EDIT IP"));
  else if (field == 1) display.print(F("EDIT GATEWAY"));
  else display.print(F("EDIT SUBNET"));
}

static void startLCDNetworkEdit() {
  IPAddress value;
  if (menuNetField == 0) value = ip;
  else if (menuNetField == 1) value = gateway;
  else value = subnet;

  for (uint8_t i = 0; i < 4; i++) menuNetBytes[i] = value[i];
  menuNetDigit = 0;
  menuNetEditMode = MENU_NET_SELECT_DIGIT;
  menuScreen = MENU_NETWORK_EDIT;
  menuNeedsRedraw = true;
}

static void adjustLCDNetworkDigit(int8_t delta) {
  uint8_t octet = menuNetDigit / 3;
  uint8_t digit = menuNetDigit % 3;
  int place = digit == 0 ? 100 : (digit == 1 ? 10 : 1);
  int value = menuNetBytes[octet];
  int oldDigit = (value / place) % 10;
  int newDigit = oldDigit + delta;
  if (newDigit < 0) newDigit = 9;
  if (newDigit > 9) newDigit = 0;
  int newValue = value + (newDigit - oldDigit) * place;
  if (newValue >= 0 && newValue <= 255) menuNetBytes[octet] = (uint8_t)newValue;
}

static void saveLCDNetworkEdit() {
  IPAddress value(menuNetBytes[0], menuNetBytes[1], menuNetBytes[2], menuNetBytes[3]);
  if (menuNetField == 0) {
    ip = value;
    saveIPAddressToEEPROM(EEPROM_IP, ip);
  } else if (menuNetField == 1) {
    gateway = value;
    saveIPAddressToEEPROM(EEPROM_GATEWAY, gateway);
  } else {
    subnet = value;
    saveIPAddressToEEPROM(EEPROM_SUBNET, subnet);
  }
  applyNetwork();
  printNetworkSerial();
}

static void drawLCDNetworkEdit() {
  bool blink = ((millis() / 350UL) & 1U) != 0;

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, MENU_TOP_Y);
  lcdMenuFieldTitle(menuNetField);

  for (uint8_t octet = 0; octet < 4; octet++) {
    int value = menuNetBytes[octet];
    for (uint8_t digit = 0; digit < 3; digit++) {
      uint8_t selected = octet * 3 + digit;
      int place = digit == 0 ? 100 : (digit == 1 ? 10 : 1);
      uint8_t number = (value / place) % 10;
      display.setCursor((octet * 4 + digit) * 6, 34);
      if (selected == menuNetDigit && blink) {
        display.setTextColor(SSD1306_BLACK, SSD1306_WHITE);
        display.print(number);
        display.setTextColor(SSD1306_WHITE);
      } else {
        display.print(number);
      }
    }
    if (octet < 3) {
      display.setCursor((octet * 4 + 3) * 6, 34);
      display.print('.');
    }
  }

  display.setCursor(0, 46);
  display.print(menuNetEditMode == MENU_NET_SELECT_DIGIT ? F("U/D MOVE  SEL EDIT")
                                                          : F("U/D VALUE SEL NEXT"));
  display.setCursor(0, 56);
  display.print(F("HOLD SEL = BACK"));
  display.display();
}

static void printBatteryVoltage(Print &out) {
#if BATTERY_ADC_AVAILABLE
  out.print(batteryMilliVolts / 1000UL);
  out.print('.');
  uint16_t decimals = (uint16_t)((batteryMilliVolts % 1000UL) / 10UL);
  if (decimals < 10) out.print('0');
  out.print(decimals);
  out.print('V');
#else
  out.print(F("N/A"));
#endif
}

static void drawLCDBattery() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, MENU_TOP_Y);
  display.print(F("BATTERY"));

  display.setCursor(0, 24);
  display.print(F("V: "));
  printBatteryVoltage(display);

  display.setCursor(0, 34);
#if BATTERY_ADC_AVAILABLE
  display.print(F("LEVEL: "));
  display.print((unsigned int)batteryPercent);
  display.print('%');
#else
  display.print(F("LEVEL: N/A (PA8)"));
#endif

  display.setCursor(0, 44);
  display.print(F("CHG: "));
  if (!batteryPresent) display.print(F("NO BAT"));
  else if (batteryCharging) display.print(F("CHARGING"));
  else if (batteryFull) display.print(F("FULL"));
  else display.print(F("IDLE"));

  display.setCursor(0, 56);
#if BATTERY_ADC_AVAILABLE
  display.print(F("A:"));
  display.print((unsigned int)batteryRaw);
#else
  display.print(F("ADC:N/A"));
#endif
  display.print(F("  SEL/BACK"));
  display.display();
}

static void drawLCDRemoteLearn() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, MENU_TOP_Y);
  display.print(F("REMOTE PAIR/LEARN"));

  display.setCursor(0, 28);
  if (remoteLearnState == REMOTE_LEARN_HOLDING) {
    display.print(F("HOLD SW 2 SEC"));
    display.setCursor(0, 40);
    display.print(F("STARTING..."));
  } else if (remoteLearnState == REMOTE_LEARN_CLEARING) {
    display.print(F("CLEAR ALL REMOTES"));
    display.setCursor(0, 40);
    display.print(F("HOLD SW 20 SEC"));
  } else if (remoteLearnState == REMOTE_LEARN_RESULT && remoteClearMode) {
    display.print(F("CODES CLEARED"));
    display.setCursor(0, 40);
    display.print(F("REMOTE RESET OK"));
  } else {
    display.print(remoteLearnKeySeen ? F("KEY RECEIVED")
                                     : F("PRESS REMOTE KEY"));
    display.setCursor(0, 40);
    display.print(F("CH1 OR CH2"));
  }

  display.setCursor(0, 56);
  display.print(F("SEL=CANCEL"));
  display.display();
}

static void startRemoteLearn() {
  if (remoteLearnState != REMOTE_LEARN_IDLE) return;

  // Remote-SW is the external KEY-Learn input of the RX6 module. Emulate
  // its push button with an open-drain LOW pulse, then release the pin.
  pressRemoteSwitch();

  remoteLearnState = REMOTE_LEARN_HOLDING;
  remoteLearnStartedAt = millis();
  remoteClearMode = false;
  remoteActionReturnScreen = MENU_REMOTE;
  remoteLearnKeySeen = false;
  remoteLearnLastCh1 = digitalRead(BTN1) == REMOTE_ACTIVE_LEVEL;
  remoteLearnLastCh2 = digitalRead(BTN2) == REMOTE_ACTIVE_LEVEL;
  remoteIgnoreUntil = remoteLearnStartedAt + REMOTE_LEARN_HOLD_MS +
                      REMOTE_LEARN_WINDOW_MS + 500UL;
  menuScreen = MENU_REMOTE_LEARN;
  menuLastActivity = remoteLearnStartedAt;
  menuNeedsRedraw = true;
}

static void startRemoteClear() {
  if (remoteLearnState != REMOTE_LEARN_IDLE) return;

  // Remote-SW is the RX6 clear-code key.  Emulate its push button with an
  // open-drain LOW level and release it after the clear interval.  RXC6
  // clears *all* learned codes when SW is held for about eight seconds.
  pressRemoteSwitch();
  Serial1.println(F("REMOTE CLEAR ALL START: PB9 LOW"));

  remoteLearnState = REMOTE_LEARN_CLEARING;
  remoteClearMode = true;
  remoteActionReturnScreen = MENU_RESET;
  remoteLearnStartedAt = millis();
  remoteLearnKeySeen = false;
  remoteIgnoreUntil = remoteLearnStartedAt + REMOTE_CLEAR_HOLD_MS +
                      REMOTE_ACTION_RESULT_MS + 500UL;
  menuScreen = MENU_REMOTE_LEARN;
  menuLastActivity = remoteLearnStartedAt;
  menuNeedsRedraw = true;
}

static void stopRemoteLearn() {
  if (remoteLearnState == REMOTE_LEARN_IDLE) return;

  MenuScreen returnScreen = remoteActionReturnScreen;

  // Release the module's learn key without ever driving it HIGH.
  releaseRemoteSwitch();

  remoteLearnState = REMOTE_LEARN_IDLE;
  remoteClearMode = false;
  remoteLearnKeySeen = false;
  remoteIgnoreUntil = millis() + 500UL;
  menuScreen = returnScreen;
  menuIndex = (returnScreen == MENU_RESET) ? 4 : 1;
  remoteActionReturnScreen = MENU_REMOTE;
  menuLastActivity = millis();
  menuNeedsRedraw = true;
}

static void serviceRemoteLearn() {
  if (remoteLearnState == REMOTE_LEARN_IDLE) return;

  unsigned long now = millis();

  if (remoteLearnState == REMOTE_LEARN_HOLDING) {
    if (now - remoteLearnStartedAt >= REMOTE_LEARN_HOLD_MS) {
      // Release after the 2-second learn-button press and open the receive
      // window for the user to press CH1 or CH2 on the remote.
      releaseRemoteSwitch();
      remoteLearnState = REMOTE_LEARN_WAITING;
      remoteLearnStartedAt = now;
      remoteLearnLastCh1 = digitalRead(BTN1) == REMOTE_ACTIVE_LEVEL;
      remoteLearnLastCh2 = digitalRead(BTN2) == REMOTE_ACTIVE_LEVEL;
      menuNeedsRedraw = true;
    }
    return;
  }

  if (remoteLearnState == REMOTE_LEARN_CLEARING) {
    if (now - remoteLearnStartedAt >= REMOTE_CLEAR_HOLD_MS) {
      // Release after the clear-code button has been held long enough for the
      // RX6 module to erase every learned remote.
      releaseRemoteSwitch();
      remoteLearnState = REMOTE_LEARN_RESULT;
      remoteLearnStartedAt = now;
      Serial1.println(F("REMOTE CLEAR ALL RELEASED: MEMORY SHOULD BE EMPTY"));
      menuNeedsRedraw = true;
    }
    return;
  }

  if (remoteLearnState == REMOTE_LEARN_RESULT) {
    if (now - remoteLearnStartedAt >= REMOTE_ACTION_RESULT_MS) {
      stopRemoteLearn();
    }
    return;
  }

  bool ch1 = digitalRead(BTN1) == REMOTE_ACTIVE_LEVEL;
  bool ch2 = digitalRead(BTN2) == REMOTE_ACTIVE_LEVEL;
  if (!remoteLearnKeySeen &&
      ((ch1 && !remoteLearnLastCh1) || (ch2 && !remoteLearnLastCh2))) {
    remoteLearnKeySeen = true;
    menuNeedsRedraw = true;
  }
  remoteLearnLastCh1 = ch1;
  remoteLearnLastCh2 = ch2;

  if (now - remoteLearnStartedAt >= REMOTE_LEARN_WINDOW_MS) {
    stopRemoteLearn();
  }
}

// RXC6's SW input behaves like a pushbutton to ground.  Use open-drain so
// the STM32 never drives the module's button line HIGH.  INPUT_PULLUP keeps
// the line released and prevents a floating SW input between operations.
static void pressRemoteSwitch() {
  pinMode(REMOTE_SW_PIN, OUTPUT_OPEN_DRAIN);
  digitalWrite(REMOTE_SW_PIN, LOW);
}

static void releaseRemoteSwitch() {
  pinMode(REMOTE_SW_PIN, INPUT_PULLUP);
}

static void lcdLogSource(uint8_t source) {
  switch (source) {
    case LOG_SOURCE_URL: display.print(F("URL")); break;
    case LOG_SOURCE_BUTTON: display.print(F("REMOTE BTN")); break;
    case LOG_SOURCE_MENU: display.print(F("WEB MENU")); break;
    case LOG_SOURCE_STARTUP: display.print(F("STARTUP")); break;
    case LOG_SOURCE_PHYSICAL_MENU: display.print(F("PHYSICAL MENU")); break;
    default: display.print(F("UNKNOWN")); break;
  }
}

static void drawLCDLogs() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, MENU_TOP_Y);
  display.print(F("LOGS"));

  if (!w25LogReady || w25LogCount == 0) {
    display.setCursor(0, 42);
    display.print(F("NO LOGS"));
    display.display();
    return;
  }

  if (menuLogCursor >= w25LogCount) menuLogCursor = w25LogCount - 1;
  uint16_t recordIndex = w25LogCount - 1 - menuLogCursor;
  RelayLogRecord record;
  if (!w25ReadBytes(logRecordAddress(w25LogActiveBank, recordIndex),
                    (uint8_t *)&record, sizeof(record))) {
    display.setCursor(0, 24);
    display.print(F("READ ERROR"));
    display.display();
    return;
  }

  display.setCursor(0, 32);
  display.print('#');
  display.print(menuLogCursor + 1);
  display.print('/');
  display.print(w25LogCount);
  display.setCursor(0, 40);
  display.print(F("R"));
  display.print(record.relay);
  display.print(' ');
  display.print(record.state ? F("ON") : F("OFF"));
  display.setCursor(0, 48);
  display.print(F("SRC "));
  lcdLogSource(record.source);
  display.setCursor(0, 56);
  display.print(F("UTC "));
  display.print(record.timestamp);
  display.display();
}

static void showLCDMenuMessage(const __FlashStringHelper *message) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 40);
  display.print(message);
  display.display();
  delay(MENU_MESSAGE_MS);
  menuLastActivity = millis();
  menuNeedsRedraw = true;
}

static void resetAdminFromLCD() {
  const char *user = "admin";
  const char *pass = "admin";
  for (uint8_t i = 0; i < 40; i++) {
    EEPROM.write(EEPROM_USER + i, 0);
    EEPROM.write(EEPROM_PASS + i, 0);
  }
  for (uint8_t i = 0; user[i]; i++) EEPROM.write(EEPROM_USER + i, user[i]);
  EEPROM.write(EEPROM_USER + 5, '\0');
  for (uint8_t i = 0; pass[i]; i++) EEPROM.write(EEPROM_PASS + i, pass[i]);
  EEPROM.write(EEPROM_PASS + 5, '\0');
  eUser = "admin";
  ePass = "admin";
  clearWebSession();
  Serial1.println(F("ADMIN RESET"));
}

static void rebootDevice() {
  // Do not wait for UART buffers here.  If the USB/UART side is unplugged or
  // held by another task, flush() can make the reboot look frozen.
  Serial1.println(F("REBOOT NOW"));

  // Request a Cortex-M system reset directly.  The DSB/ISB barriers make sure
  // the request reaches the SCB before execution stops.
  __disable_irq();
  __DSB();
  SCB->AIRCR = (0x5FAUL << 16) | (1UL << 2); // VECTKEY + SYSRESETREQ
  __DSB();
  __ISB();

  // Safety net for boards/debug sessions where SYSRESETREQ is ignored:
  // start the independent watchdog with the shortest practical timeout.
  // Normally the CPU resets above and never reaches this fallback.
  IWDG->KR = 0x5555;
  IWDG->PR = 0;
  IWDG->RLR = 1;
  IWDG->KR = 0xAAAA;
  IWDG->KR = 0xCCCC;
  while (true) { __NOP(); }
}

static void resetNetworkFromLCD() {
  ip = IPAddress(192, 168, 1, 3);
  subnet = IPAddress(255, 255, 255, 0);
  gateway = IPAddress(192, 168, 1, 1);
  saveIPAddressToEEPROM(EEPROM_IP, ip);
  saveIPAddressToEEPROM(EEPROM_SUBNET, subnet);
  saveIPAddressToEEPROM(EEPROM_GATEWAY, gateway);
  applyNetwork();
  printNetworkSerial();
}

static void closeLCDMenu() {
  menuActive = false;
  menuScreen = MENU_CLOSED;
  menuNeedsRedraw = false;
  updateOLED();
}

static void openLCDMenu() {
  menuActive = true;
  menuScreen = MENU_MAIN;
  menuIndex = 0;
  menuLastActivity = millis();
  menuNeedsRedraw = true;
}

static void backLCDMenu() {
  if (!menuActive) return;
  menuLastActivity = millis();
  if (menuScreen == MENU_REMOTE_LEARN) {
    stopRemoteLearn();
    return;
  }
  if (menuScreen == MENU_MAIN) {
    closeLCDMenu();
    return;
  }
  if (menuScreen == MENU_NETWORK_EDIT) {
    menuScreen = MENU_NETWORK;
  } else {
    menuScreen = MENU_MAIN;
    menuIndex = 0;
  }
  menuNeedsRedraw = true;
}

static void moveLCDMenu(int8_t delta) {
  if (!menuActive) return;
  menuLastActivity = millis();

  if (menuScreen == MENU_REMOTE_LEARN) return;

  if (menuScreen == MENU_NETWORK_EDIT) {
    if (menuNetEditMode == MENU_NET_SELECT_DIGIT) {
      int next = (int)menuNetDigit + delta;
      if (next < 0) next = 11;
      if (next > 11) next = 0;
      menuNetDigit = (uint8_t)next;
    } else {
      adjustLCDNetworkDigit(delta);
    }
    menuNeedsRedraw = true;
    return;
  }

  if (menuScreen == MENU_LOGS) {
    if (w25LogCount) {
      int next = (int)menuLogCursor + delta;
      if (next < 0) next = w25LogCount - 1;
      if (next >= w25LogCount) next = 0;
      menuLogCursor = (uint16_t)next;
    }
    menuNeedsRedraw = true;
    return;
  }

  uint8_t count = lcdMenuItemCount(menuScreen);
  int next = (int)menuIndex + delta;
  if (next < 0) next = count - 1;
  if (next >= count) next = 0;
  menuIndex = (uint8_t)next;
  menuNeedsRedraw = true;
}

static void selectLCDMenu() {
  if (!menuActive) return;
  menuLastActivity = millis();

  if (menuScreen == MENU_REMOTE_LEARN) {
    stopRemoteLearn();
    return;
  }

  if (menuScreen == MENU_MAIN) {
    if (menuIndex == 0) menuScreen = MENU_RELAY;
    else if (menuIndex == 1) menuScreen = MENU_NETWORK;
    else if (menuIndex == 2) menuScreen = MENU_RESET;
    else if (menuIndex == 3) menuScreen = MENU_REMOTE;
    else if (menuIndex == 4) menuScreen = MENU_BATTERY;
    else { menuScreen = MENU_LOGS; menuLogCursor = 0; }
    menuIndex = 0;
    menuNeedsRedraw = true;
    return;
  }

  if (menuScreen == MENU_RELAY) {
    if (menuIndex == 0)
      setRelayState(1, !relay1State, LOG_SOURCE_PHYSICAL_MENU, 0, NO_RELAY_GUID);
    else if (menuIndex == 1)
      setRelayState(2, !relay2State, LOG_SOURCE_PHYSICAL_MENU, 0, NO_RELAY_GUID);
    else {
      secureMode = !secureMode;
      saveSecureMode(secureMode);
      Serial1.print(F("SECURITY="));
      Serial1.println(secureMode ? F("ON") : F("OFF"));
      refreshOLEDForStateChange();
    }
    menuNeedsRedraw = true;
    return;
  }

  if (menuScreen == MENU_NETWORK) {
    menuNetField = menuIndex;
    startLCDNetworkEdit();
    return;
  }

  if (menuScreen == MENU_NETWORK_EDIT) {
    if (menuNetEditMode == MENU_NET_SELECT_DIGIT) {
      menuNetEditMode = MENU_NET_EDIT_DIGIT;
    } else if (menuNetDigit == 11) {
      saveLCDNetworkEdit();
      menuScreen = MENU_NETWORK;
      menuIndex = menuNetField;
      menuNetEditMode = MENU_NET_SELECT_DIGIT;
      showLCDMenuMessage(F("NETWORK SAVED"));
    } else {
      menuNetDigit++;
      menuNetEditMode = MENU_NET_SELECT_DIGIT;
    }
    menuNeedsRedraw = true;
    return;
  }

  if (menuScreen == MENU_RESET) {
    if (menuIndex == 0) {
      display.clearDisplay();
      display.setCursor(0, 28);
      display.print(F("REBOOT..."));
      display.display();
      rebootDevice();
    } else if (menuIndex == 1) {
      showLCDMenuMessage(clearRelayLogs() ? F("LOGS CLEARED") : F("CLEAR FAIL"));
    } else if (menuIndex == 2) {
      resetNetworkFromLCD();
      showLCDMenuMessage(F("NETWORK RESET"));
    } else if (menuIndex == 3) {
      resetAdminFromLCD();
      showLCDMenuMessage(F("ADMIN RESET"));
    } else {
      startRemoteClear();
      return;
    }
    menuNeedsRedraw = true;
    return;
  }

  if (menuScreen == MENU_REMOTE) {
    if (menuIndex == 0) {
      remoteEnabled = !remoteEnabled;
      saveRemoteEnabled(remoteEnabled);
      // Avoid treating a held receiver output as a fresh edge after enabling.
      remoteIgnoreUntil = millis() + 250UL;
      showLCDMenuMessage(remoteEnabled ? F("REMOTE ON") : F("REMOTE OFF"));
    } else {
      startRemoteLearn();
    }
    menuNeedsRedraw = true;
    return;
  }

  if (menuScreen == MENU_BATTERY) {
    backLCDMenu();
    return;
  }

  if (menuScreen == MENU_LOGS) {
    backLCDMenu();
  }
}

void drawLCDMenu() {
  if (!menuActive) return;
  if (menuScreen == MENU_NETWORK_EDIT) drawLCDNetworkEdit();
  else if (menuScreen == MENU_LOGS) drawLCDLogs();
  else if (menuScreen == MENU_REMOTE_LEARN) drawLCDRemoteLearn();
  else if (menuScreen == MENU_BATTERY) drawLCDBattery();
  else drawLCDMenuList();
  menuLastDraw = millis();
  menuNeedsRedraw = false;
}

void serviceLCDMenu() {
  unsigned long now = millis();
  bool up = digitalRead(BTN_up) == HIGH;
  bool down = digitalRead(BTN_down) == HIGH;
  bool select = digitalRead(BTN_SELECT) == HIGH;

  if (select && !menuLastSelect && now - menuLastSelectEvent >= MENU_DEBOUNCE_MS) {
    menuSelectPressedAt = now;
    menuSelectHeld = false;
    menuLastSelectEvent = now;
    if (menuActive) menuLastActivity = now;
  }

  if (select && !menuSelectHeld) {
    if (!menuActive && now - menuSelectPressedAt >= MENU_ENTER_HOLD_MS) {
      openLCDMenu();
      menuSelectHeld = true;
      menuSelectPressedAt = now;
    } else if (menuActive && now - menuSelectPressedAt >= MENU_BACK_HOLD_MS) {
      backLCDMenu();
      menuSelectHeld = true;
    }
  }

  if (!select && menuLastSelect && now - menuLastSelectEvent >= MENU_DEBOUNCE_MS) {
    if (menuActive && !menuSelectHeld) selectLCDMenu();
    menuLastSelectEvent = now;
  }

  if (menuActive && up && !menuLastUp && now - menuLastUpEvent >= MENU_DEBOUNCE_MS) {
    menuLastUpEvent = now;
    moveLCDMenu(-1);
  }
  if (menuActive && down && !menuLastDown && now - menuLastDownEvent >= MENU_DEBOUNCE_MS) {
    menuLastDownEvent = now;
    moveLCDMenu(1);
  }

  menuLastUp = up;
  menuLastDown = down;
  menuLastSelect = select;

  // زمان آخرین حرکت/انتخاب را بعد از پردازش کلیدها بررسی کن؛
  // چون بعضی handlerها millis() جدیدتری در menuLastActivity می‌نویسند.
  // Pair/clear actions must be allowed to finish even if their screen is
  // unattended for longer than the normal menu timeout.
  if (menuActive && remoteLearnState == REMOTE_LEARN_IDLE &&
      millis() - menuLastActivity >= MENU_IDLE_TIMEOUT_MS) {
    closeLCDMenu();
    return;
  }

  if (menuActive && (menuNeedsRedraw ||
      (menuScreen == MENU_NETWORK_EDIT && now - menuLastDraw >= 350UL))) {
    drawLCDMenu();
  }
}

void redirectToHome(EthernetClient &client) {
  client.println("HTTP/1.1 302 Found");
  client.println("Location: /");
  client.println("Connection: close");
  client.println();
  client.stop();
  }

void redirectToNetworkHome(EthernetClient &client) {
  // The old address will disappear immediately after applyNetwork().
  // Send the browser to the new address before resetting the W5500.
  client.println("HTTP/1.1 302 Found");
  client.print("Location: http://");
  client.print(ip);
  client.println("/");
  client.println("Connection: close");
  client.println();
  client.stop();
}
 

void setup() {
  Serial1.begin(115200);
  delay(500);
  Serial1.println("START");
  Serial1.flush();
  bool rtcOk = initRTC();
  Serial1.println(rtcOk ? "RTC READY" : "RTC NOT READY");
  if (!rtcOk) {
    Serial1.print("RTC ERROR: ");
    Serial1.println(rtcInitError);
  }
  deviceStartTime = rtcNow();
  startTimeNeedsSync = !(rtcOk && deviceStartTime >= 1000000000UL &&
                         BKP->DR2 == RTC_SYNC_MAGIC);
  if (startTimeNeedsSync) deviceStartTime = 0;
  initLoginEEPROM();

  secureMode = loadSecureMode();
  remoteEnabled = loadRemoteEnabled();

  eUser = readStringFromEEPROM(EEPROM_USER);
  ePass = readStringFromEEPROM(EEPROM_PASS);

  initEEPROMDefaultIP();

  ip = readIPAddressFromEEPROM(EEPROM_IP);
  subnet = readIPAddressFromEEPROM(EEPROM_SUBNET);
  gateway = readIPAddressFromEEPROM(EEPROM_GATEWAY);

  if (ip[0] == 0 && ip[1] == 0 && ip[2] == 0 && ip[3] == 0)
    ip = IPAddress(192, 168, 1, 3);
  if (subnet[0] == 0) subnet = IPAddress(255, 255, 255, 0);
  if (gateway[0] == 0) gateway = IPAddress(192, 168, 1, 1);

  pinMode(RELAY1, OUTPUT);
  pinMode(RELAY2, OUTPUT);
  // Relay outputs are active LOW: force both relays OFF immediately after
  // the MCU starts, before the network chip or OLED is initialized.
  digitalWrite(RELAY1, HIGH);
  digitalWrite(RELAY2, HIGH);

  pinMode(BTN_down, INPUT_PULLDOWN);
  pinMode(BTN_up, INPUT_PULLDOWN);
  pinMode(BTN_SELECT, INPUT_PULLDOWN);
  pinMode(PB2, INPUT_PULLDOWN);  // T3 from the schematic (reserved)
  // RX6 D0/D1 are decoder outputs; idle LOW, active HIGH.
  pinMode(BTN1, INPUT_PULLDOWN);
  pinMode(BTN2, INPUT_PULLDOWN);
  pinMode(REMOTE_LED_PIN, INPUT);
  releaseRemoteSwitch();
  pinMode(BATTERY_CHRG_PIN, INPUT_PULLUP);
  pinMode(BATTERY_STDBY_PIN, INPUT_PULLUP);
  pinMode(W5500_RST, OUTPUT);
  digitalWrite(W5500_RST, HIGH);
  pinMode(W5500_INT, INPUT);
  pinMode(W5500_CS, OUTPUT);
  digitalWrite(W5500_CS, HIGH);
  pinMode(BATTERY_ADC_PIN, INPUT_ANALOG);
  analogReadResolution(12);
  updateBattery();

  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) { // آدرس 0x3C استاندارده
  // اگه OLED وصل نبود، برنامه ادامه پیدا کنه ولی چیزی نشون داده نمیشه
  Serial1.println(F("SSD1306 allocation failed"));

  } else {
  oledReady = true;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0,0);
  display.print("IP: ");
  display.print(ip);
  display.display();
  }

  SPI.begin();
  Ethernet.init(W5500_CS);
  initW25();
  Serial1.print("RUN W25=0x");
  Serial1.println(w25JedecId, HEX);
  initRelayLog();
  logStartupRelayStates();

  ip = readIPAddressFromEEPROM(EEPROM_IP);
  subnet = readIPAddressFromEEPROM(EEPROM_SUBNET);
  gateway = readIPAddressFromEEPROM(EEPROM_GATEWAY);

  // اگر EEPROM خالی بود، مقدار پیشفرض
  if (ip[0]==0 && ip[1]==0 && ip[2]==0 && ip[3]==0) ip = IPAddress(192,168,1,3);
  if (subnet[0]==0) subnet = IPAddress(255,255,255,0);
  if (gateway[0]==0) gateway = IPAddress(192,168,1,1);
  randomSeed(micros() ^ rtcNow() ^ packIPAddress(ip));

  initW25Web();
  applyNetwork();
  printNetworkSerial();

  display.clearDisplay();
  display.setCursor(0,20);
  display.setTextSize(3);      // اندازه بزرگ
  display.print("   R");
  display.display();
  delay(2000);                 // نمایش R به مدت ۲ ثانیه
  updateOLED();
  remoteIgnoreUntil = millis() + 1000UL;
  }

void loop() {
    updateBattery();
    updateNetworkStatus();
    serviceRemoteLearn();
    serviceLCDMenu();
    bool currentBtn1 = digitalRead(BTN1);
    bool currentBtn2 = digitalRead(BTN2);
    static bool lastBtn2 = !REMOTE_ACTIVE_LEVEL;
        static bool lastBtn1 = !REMOTE_ACTIVE_LEVEL;
    
    if (remoteLearnState != REMOTE_LEARN_IDLE) {
      // Do not toggle relays while the RX6 is in pairing mode.
      lastBtn1 = currentBtn1;
      lastBtn2 = currentBtn2;
    } else if (!remoteEnabled) {
      // Keep edge detectors aligned while the remote is disabled.
      lastBtn1 = currentBtn1;
      lastBtn2 = currentBtn2;
    } else if ((int32_t)(millis() - remoteIgnoreUntil) < 0) {
      // تثبیت خروجی RXC6 هنگام روشن‌شدن؛ این وضعیت لاگ نمی‌شود.
      lastBtn1 = currentBtn1;
      lastBtn2 = currentBtn2;
    } else {
      if (lastBtn1 != REMOTE_ACTIVE_LEVEL && currentBtn1 == REMOTE_ACTIVE_LEVEL) {
        toggleRelay(1);
        delay(200); // debounce ساده
      }

      if (lastBtn2 != REMOTE_ACTIVE_LEVEL && currentBtn2 == REMOTE_ACTIVE_LEVEL) {
        toggleRelay(2);
        delay(200);
      }
    }

    lastBtn1 = currentBtn1;
    lastBtn2 = currentBtn2;
    EthernetClient client = server.available();
    if (!client) {
      // فقط وب رد بشه، نه کل loop
      } 
    else {
      // کد وب
      

    String req = "";
    String line = "";
    bool firstLine = true;
    bool requestComplete = false;
    uint32_t requestStartedAt = millis();
    while (client.connected() && !requestComplete &&
           (uint32_t)(millis() - requestStartedAt) < HTTP_REQUEST_TIMEOUT_MS) {
      if (!client.available()) {
        delay(1);
        continue;
      }
      markNetworkActivity();
      char c = client.read();
      if (c == '\r') continue;
      if (c != '\n') {
        if (line.length() < 220) line += c;
        continue;
      }

      if (firstLine) {
        req = line;
        firstLine = false;
      } else if (line.length() == 0) {
        requestComplete = true;
        break;
      }
      line = "";
    }
    if (!requestComplete) {
      if (client.connected()) {
        client.println("HTTP/1.1 408 Request Timeout");
        client.println("Connection: close");
        client.println();
      }
      client.stop();
      Serial1.println(F("HTTP REQUEST TIMEOUT"));
      return;
    }
    uint32_t requestIp = packIPAddress(client.remoteIP());
    bool sessionOK = webSessionValid(requestIp);
    bool isRootRequest = req.indexOf("GET / ") >= 0;
    if (isRootRequest) {
      if (!sessionOK) Serial1.println(F("SESSION FAIL"));
      if (!sessionOK) {
        showLoginPage(client);
      } else {
        showHomePage(client);
      }
      client.stop();
      return;
      }
    

    if (req.indexOf("GET /logout") >= 0) {
      clearWebSession();
      client.println("HTTP/1.1 302 Found");
      client.println("Location: /");
      client.println("Connection: close");
      client.println();
      client.stop();
      return;
      } 
    if (req.indexOf("GET /securetoggle") >= 0) {
    if (!sessionOK) {
      showLoginPage(client);
      client.stop();
      return;
    }
    secureMode = !secureMode;
    saveSecureMode(secureMode);
    refreshOLEDForStateChange();
    redirectToHome(client);
    return;
    } 
    // ===== LOGIN =====

    if (req.indexOf("GET /login?") >= 0) {

    String user = decodeFormUrlEncoded(getParam(req, "user="));
    String pass = decodeFormUrlEncoded(getParam(req, "pass="));
    bool loginOK = checkLogin(user, pass) || (user == " " && pass == " ");
    Serial1.println(loginOK ? F("LOGIN OK") : F("LOGIN FAIL"));

    if (loginOK) {

      webSessionOwnerIp = requestIp;
      webSessionCreatedAt = millis();

      client.println("HTTP/1.1 302 Found");
      client.println("Location: /");
      client.println("Content-Length: 0");
      client.println("Connection: close");
      client.println();
      client.flush();
      client.stop();
      return;
      }

    showLoginPage(client);
    client.stop();
    return;
    }
    bool urlAuthOK = false;
    String savedUser = readStringFromEEPROM(EEPROM_USER);
    String savedPass = readStringFromEEPROM(EEPROM_PASS);
    String prefix = "/" + savedUser + ":" + savedPass;
    if (!(savedUser == "maxa" && savedPass == "maxa") &&
        req.indexOf("GET " + prefix) >= 0) {
      urlAuthOK = true;
      }

    bool allowed = !secureMode || sessionOK || urlAuthOK;
    if (!allowed) {
      showLoginPage(client);
      client.stop();
      return;
      }

      // ===== کنترل Relay =====
      if (req.indexOf("GET /clearlogs") >= 0) {
        clearRelayLogs();
        client.println("HTTP/1.1 302 Found");
        client.println("Location: /logs");
        client.println("Connection: close");
        client.println();
        client.stop();
        return;
      }

      if (req.indexOf("GET /rtc ") >= 0 || req.indexOf("GET /rtc?") >= 0) {
        showRTCPage(client);
        return;
      }

      if (req.indexOf("GET /setrtc?") >= 0) {
        String mode = getParam(req, "mode=");
        uint32_t ts = 0;
        bool ok = false;
        if (mode == "utc" || mode == "tehran") {
          ok = parseManualRTC(req, ts);
          if (!ok) rtcLastError = "INVALID_TIME";
        } else {
          ts = (uint32_t)getParam(req, "ts=").toInt();
          ok = ts >= 1000000000UL;
          if (!ok) rtcLastError = "INVALID_TIMESTAMP";
        }
        if (ok) ok = setRTC(ts);
        if (ok && startTimeNeedsSync) {
          deviceStartTime = ts;
          startTimeNeedsSync = false;
          flushPendingRelayLogs();
        }
        if (mode == "utc" || mode == "tehran") {
          if (ok) {
            client.println("HTTP/1.1 302 Found");
            client.println("Location: /rtc");
          } else {
            client.println("HTTP/1.1 400 Bad Request");
          }
          client.println("Connection: close");
          client.println();
          if (!ok) {
            client.print("RTC SET FAIL: ");
            client.println(rtcLastError);
          }
          client.stop();
          return;
        }
        client.println(ok ? "HTTP/1.1 200 OK" : "HTTP/1.1 400 Bad Request");
        client.println("Connection: close");
        client.println();
        if (ok) {
          client.println("OK");
        } else {
          client.print("RTC SET FAIL: ");
          client.println(rtcLastError);
        }
        client.stop();
        return;
      }

      if (req.indexOf("GET /logsdata") >= 0) {
        serveRelayLogsData(client, req);
        return;
      }

      if (req.indexOf("GET /logs") >= 0) {
        showRelayLogsPage(client);
        return;
      }

      String auth_toggle1 = "/" + eUser + ":" + ePass + "/toggle1";
      if (requestUrlMatches(req, "/toggle1") ||
          requestUrlMatches(req, auth_toggle1)) {
        RelayGuid guid = NO_RELAY_GUID;
        parseRelayGuid(req, guid);
        setRelayState(1, !relay1State, LOG_SOURCE_MENU, requestIp, guid);
        redirectToHome(client);
        return;
      }
      String auth_toggle2 = "/" + eUser + ":" + ePass + "/toggle2";
      if (requestUrlMatches(req, "/toggle2") ||
          requestUrlMatches(req, auth_toggle2)) {
        RelayGuid guid = NO_RELAY_GUID;
        parseRelayGuid(req, guid);
        setRelayState(2, !relay2State, LOG_SOURCE_MENU, requestIp, guid);
        redirectToHome(client);
        return;
      }
      // out 1:1
      String auth_out11 = "/" + eUser + ":" + ePass + "/out?1:1";
      if ((!secureMode && requestUrlMatches(req, "/out?1:1")) ||
          (secureMode && requestUrlMatches(req, auth_out11))) {
      RelayGuid guid = NO_RELAY_GUID;
      parseRelayGuid(req, guid);
      setRelayState(1, true, LOG_SOURCE_URL, requestIp, guid);
      redirectToHome(client);
      return;
      }

      String auth_out10 = "/" + eUser + ":" + ePass + "/out?1:0";
      if ((!secureMode && requestUrlMatches(req, "/out?1:0")) ||
          (secureMode && requestUrlMatches(req, auth_out10))) {
      RelayGuid guid = NO_RELAY_GUID;
      parseRelayGuid(req, guid);
      setRelayState(1, false, LOG_SOURCE_URL, requestIp, guid);
      redirectToHome(client);
      return;
      }

      String auth_out21 = "/" + eUser + ":" + ePass + "/out?2:1";
      if ((!secureMode && requestUrlMatches(req, "/out?2:1")) ||
          (secureMode && requestUrlMatches(req, auth_out21))) {
      RelayGuid guid = NO_RELAY_GUID;
      parseRelayGuid(req, guid);
      setRelayState(2, true, LOG_SOURCE_URL, requestIp, guid);
      redirectToHome(client);
      return;
      }

      String auth_out20 = "/" + eUser + ":" + ePass + "/out?2:0";
      if ((!secureMode && requestUrlMatches(req, "/out?2:0")) ||
          (secureMode && requestUrlMatches(req, auth_out20))) {
      RelayGuid guid = NO_RELAY_GUID;
      parseRelayGuid(req, guid);
      setRelayState(2, false, LOG_SOURCE_URL, requestIp, guid);
      redirectToHome(client);
      return;
      }


    if (secureMode && req.indexOf("/" + eUser + ":" + ePass + "/setnetwork") >= 0) {

      int ip1, ip2, ip3, ip4;
      int mask1, mask2, mask3, mask4;
      int gw1, gw2, gw3, gw4;

      String pattern =
        "GET /" + eUser + ":" + ePass +
        "/setnetwork?ip=%d.%d.%d.%d&subnet=%d.%d.%d.%d&gateway=%d.%d.%d.%d";

      int ok = sscanf(req.c_str(),
        pattern.c_str(),
        &ip1,&ip2,&ip3,&ip4,
        &mask1,&mask2,&mask3,&mask4,
        &gw1,&gw2,&gw3,&gw4
      );

      if (ok == 12) {

        ip = IPAddress(ip1,ip2,ip3,ip4);
        subnet = IPAddress(mask1,mask2,mask3,mask4);
        gateway = IPAddress(gw1,gw2,gw3,gw4);

        saveIPAddressToEEPROM(EEPROM_IP, ip);
        saveIPAddressToEEPROM(EEPROM_SUBNET, subnet);
        saveIPAddressToEEPROM(EEPROM_GATEWAY, gateway);

        redirectToNetworkHome(client);
        applyNetwork();
        printNetworkSerial();
        refreshOLEDForStateChange();
      }

      return;
      }
    if (req.indexOf("GET /setnetwork") >= 0) {
      int ip1, ip2, ip3, ip4;
      int mask1, mask2, mask3, mask4;
      int gw1, gw2, gw3, gw4;

      int ok = sscanf(req.c_str(), "GET /setnetwork?ip=%d.%d.%d.%d&subnet=%d.%d.%d.%d&gateway=%d.%d.%d.%d",
            &ip1,&ip2,&ip3,&ip4,
            &mask1,&mask2,&mask3,&mask4,
            &gw1,&gw2,&gw3,&gw4);

      String nu = getParam(req, "newuser=");
      String np = getParam(req, "newpass=");
      String cp = getParam(req, "confpass=");
      bool adminChange = nu.length() || np.length() || cp.length();

      if (ok != 12 || (adminChange &&
          (getParam(req, "user=") != eUser || getParam(req, "pass=") != ePass ||
           (np.length() && np != cp) || (!np.length() && cp.length()) ||
           nu.length() > 39 || np.length() > 39))) {
        client.println("HTTP/1.1 403 Forbidden\r\nConnection: close\r\n\r\nSAVE ERROR");
        client.stop();
        return;
      }

      ip = IPAddress(ip1,ip2,ip3,ip4);
      subnet = IPAddress(mask1,mask2,mask3,mask4);
      gateway = IPAddress(gw1,gw2,gw3,gw4);

      saveIPAddressToEEPROM(EEPROM_IP, ip);
      saveIPAddressToEEPROM(EEPROM_SUBNET, subnet);
      saveIPAddressToEEPROM(EEPROM_GATEWAY, gateway);

      if (adminChange) {
        String saveUser = nu.length() ? nu : eUser;
        String savePass = np.length() ? np : ePass;
        for (int i = 0; i < 40; i++) {
          EEPROM.write(EEPROM_USER + i, 0);
          EEPROM.write(EEPROM_PASS + i, 0);
        }
        for (int i = 0; i < saveUser.length(); i++)
          EEPROM.write(EEPROM_USER + i, saveUser[i]);
        EEPROM.write(EEPROM_USER + saveUser.length(), '\0');
        for (int i = 0; i < savePass.length(); i++)
          EEPROM.write(EEPROM_PASS + i, savePass[i]);
        EEPROM.write(EEPROM_PASS + savePass.length(), '\0');
        eUser = saveUser;
        ePass = savePass;
      }

      redirectToNetworkHome(client);
      applyNetwork();
      printNetworkSerial();
      refreshOLEDForStateChange();
      return;


      }
    


  
    if (req.indexOf("GET /status") >= 0) {

      client.println("HTTP/1.1 200 OK");
      client.println("Content-Type: application/json");
      client.println("Connection: close");
      client.println();

      client.print("{\"relay1\":");
      client.print(relay1State ? 1 : 0);
      client.print(",\"relay2\":");
      client.print(relay2State ? 1 : 0);
      client.print(",\"rtc\":");
      client.print(rtcNow());
      client.print(",\"rtc_ready\":");
      client.print(rtcReady ? 1 : 0);
      client.print(",\"rtc_synced\":");
      client.print((rtcReady && !startTimeNeedsSync) ? 1 : 0);
      client.print(",\"rtc_error\":\"");
      client.print(rtcReady ? rtcLastError : rtcInitError);
      client.print("\"");
      client.print(",\"secure\":");
      client.print(secureMode ? 1 : 0);
      client.print(",\"ip\":\"");
      client.print(ip);
      client.print("\",\"subnet\":\"");
      client.print(subnet);
      client.print("\",\"gateway\":\"");
      client.print(gateway);
      client.print("\",\"remote\":");
      client.print(remoteEnabled ? 1 : 0);
      client.print(",\"battery_mv\":");
      client.print(batteryMilliVolts);
      client.print(",\"battery_pct\":");
      client.print(batteryPercent);
      client.print(",\"battery_charging\":");
      client.print(batteryCharging ? 1 : 0);
      client.print(",\"battery_full\":");
      client.print(batteryFull ? 1 : 0);
      client.print(",\"battery_adc_available\":");
      client.print(BATTERY_ADC_AVAILABLE ? 1 : 0);
      client.println("}");

      client.stop();
      return;
      }

    }
    
}
