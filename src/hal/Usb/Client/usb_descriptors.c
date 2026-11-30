/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2019 Ha Thach (tinyusb.org)
 * Modifications are (c) 2022-2025 James Smith of OrangeFox86
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

#include "tusb.h"
#include "device/usbd_pvt.h"
#include "usb_descriptors.h"
#include "class/hid/hid.h"
#include "class/hid/hid_device.h"
#include "pico/unique_id.h"
#include "configuration.h"
#include "dpp_version.h"
#include <string.h>
#include <stdio.h>

#include <hal/Usb/client_usb_interface.h>

#define DPP_STRINGIFY(x) #x
#define DPP_EXPAND_AND_STRINGIFY(x) DPP_STRINGIFY(x)
#define DPP_RELEASE_VERSION_STR DPP_EXPAND_AND_STRINGIFY(DPP_RELEASE_VERSION_MAJOR) "." DPP_EXPAND_AND_STRINGIFY(DPP_RELEASE_VERSION_MINOR) "." DPP_EXPAND_AND_STRINGIFY(DPP_RELEASE_VERSION_PATCH)

static_assert(DPP_RELEASE_VERSION_MAJOR < 100, "Cannot pack DPP_RELEASE_VERSION_MAJOR into version BCD");
static_assert(DPP_RELEASE_VERSION_MINOR < 10, "Cannot pack DPP_RELEASE_VERSION_MINOR into version BCD");
static_assert(DPP_RELEASE_VERSION_PATCH < 10, "Cannot pack DPP_RELEASE_VERSION_PATCH into version BCD");

#define DPP_RELEASE_VERSION_MAJOR_UPPER ((DPP_RELEASE_VERSION_MAJOR / 10U) & 0xF)
#define DPP_RELEASE_VERSION_MAJOR_LOWER ((DPP_RELEASE_VERSION_MAJOR % 10U) & 0xF)

#define DPP_RELEASE_VERSION_BCD ((DPP_RELEASE_VERSION_MAJOR_UPPER << 12) | (DPP_RELEASE_VERSION_MAJOR_LOWER << 8) | (DPP_RELEASE_VERSION_MINOR << 4) | DPP_RELEASE_VERSION_PATCH)

static uint8_t numberOfGamepads = 0;
static bool enabledGamepads[MAX_NUMBER_OF_USB_GAMEPADS] = {};

void set_usb_descriptor_gamepad_en(uint8_t idx, bool en)
{
    if (idx >= MAX_NUMBER_OF_USB_GAMEPADS)
    {
        return;
    }

    if (enabledGamepads[idx] != en)
    {
        enabledGamepads[idx] = en;
        if (en)
        {
            ++numberOfGamepads;
        }
        else
        {
            --numberOfGamepads;
        }
    }
}

bool is_usb_descriptor_gamepad_en(uint8_t idx)
{
    if (idx >= MAX_NUMBER_OF_USB_GAMEPADS)
    {
        return false;
    }

    return enabledGamepads[idx];
}

int16_t usb_gamepad_instance_to_index(uint8_t instance)
{
    int16_t idx = -1;
    ++instance;
    while(instance > 0)
    {
        if (idx >= MAX_NUMBER_OF_USB_GAMEPADS)
        {
            return -1;
        }

        if (enabledGamepads[++idx])
        {
            --instance;
        }
    }
    return idx;
}

#define GET_NUM_BUTTONS(numPlayers, playerIdx) ((numPlayers == 1 && playerIdx == 0) ? 32 : (31 - playerIdx))

// Contains some tweaks from normal gamepad definition
#undef TUD_HID_REPORT_DESC_GAMEPAD
#define TUD_HID_REPORT_DESC_GAMEPAD(numPlayers, playerIdx) \
  HID_USAGE_PAGE ( HID_USAGE_PAGE_DESKTOP     )                 ,\
  HID_USAGE      ( HID_USAGE_DESKTOP_GAMEPAD  )                 ,\
  HID_COLLECTION ( HID_COLLECTION_APPLICATION )                 ,\
    HID_REPORT_ID( GAMEPAD_MAIN_REPORT_ID )                     \
    /* 8 bit X, Y */ \
    HID_USAGE_PAGE     ( HID_USAGE_PAGE_DESKTOP                 ) ,\
    HID_USAGE          ( HID_USAGE_DESKTOP_X                    ) ,\
    HID_USAGE          ( HID_USAGE_DESKTOP_Y                    ) ,\
    HID_LOGICAL_MIN    ( MIN_ANALOG_VALUE                       ) ,\
    HID_LOGICAL_MAX    ( MAX_ANALOG_VALUE                       ) ,\
    HID_REPORT_COUNT   ( 2                                      ) ,\
    HID_REPORT_SIZE    ( 8                                      ) ,\
    HID_INPUT          ( HID_DATA | HID_VARIABLE | HID_ABSOLUTE ) ,\
    /* 8 bit Z, Rz */ \
    HID_USAGE_PAGE     ( HID_USAGE_PAGE_DESKTOP                 ) ,\
    HID_USAGE          ( HID_USAGE_DESKTOP_Z                    ) ,\
    HID_USAGE          ( HID_USAGE_DESKTOP_RZ                   ) ,\
    HID_LOGICAL_MIN    ( MIN_TRIGGER_VALUE                      ) ,\
    HID_LOGICAL_MAX    ( MAX_TRIGGER_VALUE                      ) ,\
    HID_REPORT_COUNT   ( 2                                      ) ,\
    HID_REPORT_SIZE    ( 8                                      ) ,\
    HID_INPUT          ( HID_DATA | HID_VARIABLE | HID_ABSOLUTE ) ,\
    /* 8 bit Rx, Ry (physical range used to determine player index on android) */ \
    HID_USAGE_PAGE     ( HID_USAGE_PAGE_DESKTOP                 ) ,\
    HID_USAGE          ( HID_USAGE_DESKTOP_RX                   ) ,\
    HID_USAGE          ( HID_USAGE_DESKTOP_RY                   ) ,\
    HID_LOGICAL_MIN    ( MIN_ANALOG_VALUE                       ) ,\
    HID_LOGICAL_MAX    ( MAX_ANALOG_VALUE                       ) ,\
    HID_UNIT           ( 0x12                                   ) ,\
    HID_UNIT_EXPONENT  ( 0                                      ) ,\
    HID_PHYSICAL_MIN   ( 0                                      ) ,\
    HID_PHYSICAL_MAX   ( playerIdx + 1                          ) ,\
    HID_REPORT_COUNT   ( 2                                      ) ,\
    HID_REPORT_SIZE    ( 8                                      ) ,\
    HID_INPUT          ( HID_DATA | HID_VARIABLE | HID_ABSOLUTE ) ,\
    /* 8 bit DPad/Hat Button Map  */ \
    HID_USAGE_PAGE     ( HID_USAGE_PAGE_DESKTOP                 ) ,\
    HID_USAGE          ( HID_USAGE_DESKTOP_HAT_SWITCH           ) ,\
    HID_LOGICAL_MIN    ( 1                                      ) ,\
    HID_LOGICAL_MAX    ( 8                                      ) ,\
    HID_PHYSICAL_MIN   ( 0                                      ) ,\
    HID_PHYSICAL_MAX_N ( 315, 2                                 ) ,\
    HID_REPORT_COUNT   ( 1                                      ) ,\
    HID_REPORT_SIZE    ( 8                                      ) ,\
    HID_INPUT          ( HID_DATA | HID_VARIABLE | HID_ABSOLUTE ) ,\
    /* Up to 32 bit Button Map (less than 32 to index players on some systems) */ \
    HID_USAGE_PAGE     ( HID_USAGE_PAGE_BUTTON                  ) ,\
    HID_USAGE_MIN      ( 1                                      ) ,\
    HID_USAGE_MAX      ( GET_NUM_BUTTONS(numPlayers, playerIdx) ) ,\
    HID_LOGICAL_MIN    ( 0                                      ) ,\
    HID_LOGICAL_MAX    ( 1                                      ) ,\
    HID_REPORT_COUNT   ( GET_NUM_BUTTONS(numPlayers, playerIdx) ) ,\
    HID_REPORT_SIZE    ( 1                                      ) ,\
    HID_INPUT          ( HID_DATA | HID_VARIABLE | HID_ABSOLUTE ) ,\
    /* To pad things out to exactly 12 bytes */ \
    HID_USAGE_PAGE_N   ( HID_USAGE_PAGE_VENDOR, 2               ) ,\
    HID_USAGE_MIN      ( 1                                      ) ,\
    HID_USAGE_MAX      ( 8 + (32 - GET_NUM_BUTTONS(numPlayers, playerIdx))) ,\
    HID_LOGICAL_MIN    ( 0                                      ) ,\
    HID_LOGICAL_MAX    ( 1                                      ) ,\
    HID_REPORT_COUNT   ( 8 + (32 - GET_NUM_BUTTONS(numPlayers, playerIdx))) ,\
    HID_REPORT_SIZE    ( 1                                      ) ,\
    HID_INPUT          ( HID_DATA | HID_VARIABLE | HID_ABSOLUTE ) ,\
  HID_COLLECTION_END

//--------------------------------------------------------------------+
// Device Descriptors
//--------------------------------------------------------------------+
tusb_desc_device_t const desc_device =
{
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0210, // (2.1.0) at least 2.0.1 or 3.x.x for BOS & webUSB

    // Use Interface Association Descriptor (IAD) for CDC
    // As required by USB Specs IAD's subclass must be common class (2) and protocol must be IAD (1)
    .bDeviceClass       = TUSB_CLASS_MISC,
    .bDeviceSubClass    = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol    = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,

    // VID 1209 comes from https://pid.codes/
    // PID 2F07 is a subassignment granted through github
    // https://github.com/pidcodes/pidcodes.github.com/blob/74f95539d2ad737c1ba2871eeb25b3f5f5d5c790/1209/2F07/index.md
    // NOTE: default DreamPicoPort-API filter uses these vendor and product IDs
    .idVendor           = 0x1209,
    .idProduct          = 0x2F07,

    .bcdDevice          = DPP_RELEASE_VERSION_BCD,

    .iManufacturer      = 0x01,
    .iProduct           = 0x02,
    .iSerialNumber      = 0x03,

    .bNumConfigurations = 0x01
};

// Invoked when received GET DEVICE DESCRIPTOR
// Application return pointer to descriptor
uint8_t const *tud_descriptor_device_cb(void) {
    return (uint8_t const *) &desc_device;
}

//--------------------------------------------------------------------+
// HID Report Descriptor
//--------------------------------------------------------------------+

uint8_t desc_hid_report[] =
{
    TUD_HID_REPORT_DESC_GAMEPAD(MAX_NUMBER_OF_USB_GAMEPADS, 0)
};

// Invoked when received GET HID REPORT DESCRIPTOR
// Application return pointer to descriptor
// Descriptor contents must exist long enough for transfer to complete
uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    if (instance < numberOfGamepads)
    {
        int16_t idx = usb_gamepad_instance_to_index(instance);
        if (idx < 0)
        {
            return NULL;
        }

        uint8_t buff[] = {TUD_HID_REPORT_DESC_GAMEPAD(numberOfGamepads, idx)};
        memcpy(desc_hid_report, buff, sizeof(desc_hid_report));
        return desc_hid_report;
    }

    return NULL;
}

//--------------------------------------------------------------------+
// Configuration Descriptor
//--------------------------------------------------------------------+

// A dummy interface is just an interface descriptor with no endpoints
#define DUMMY_ITF_DESC_LEN 9

#define GET_CONFIG_LEN(numGamepads, cdcEn, mscEn) \
    ( \
        TUD_CONFIG_DESC_LEN + \
        (numGamepads * TUD_HID_DESC_LEN) + \
        ((MAX_NUMBER_OF_USB_GAMEPADS - numGamepads) * DUMMY_ITF_DESC_LEN) + \
        (cdcEn ? TUD_CDC_DESC_LEN : (NUM_ITF_CDC * DUMMY_ITF_DESC_LEN)) + \
        (mscEn ? TUD_MSC_DESC_LEN : (NUM_ITF_MSC * DUMMY_ITF_DESC_LEN)) + \
        (NUM_ITF_WEBUSB * TUD_VENDOR_DESC_LEN) \
    )

// Endpoint definitions (must all be unique)
#define EPIN_GAMEPAD1   (0x84)
#define EPIN_GAMEPAD2   (0x83)
#define EPIN_GAMEPAD3   (0x82)
#define EPIN_GAMEPAD4   (0x81)
#define EPOUT_MSC       (0x05)
#define EPIN_MSC        (0x85)
#define EPIN_CDC_NOTIF  (0x86)
#define EPOUT_CDC       (0x07)
#define EPIN_CDC        (0x87)
#define EPOUT_WEBUSB1   (0x08)
#define EPIN_WEBUSB1    (0x88)
#define EPOUT_WEBUSB2   (0x09)
#define EPIN_WEBUSB2    (0x89)

#define PLAYER_TO_STR_IDX(player) (player + 4)

uint8_t player_to_epin(uint8_t player)
{
    switch (player)
    {
        case 0: return EPIN_GAMEPAD1;
        case 1: return EPIN_GAMEPAD2;
        case 2: return EPIN_GAMEPAD3;
        default:
        case 3: return EPIN_GAMEPAD4;
    }
}

#define CONFIG_HEADER(numGamepads, cdcEn, mscEn) \
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, GET_CONFIG_LEN(numGamepads, cdcEn, mscEn), TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 500)

#define DUMMY_ITF_DESCRIPTOR(itfNum) \
    DUMMY_ITF_DESC_LEN, TUSB_DESC_INTERFACE, itfNum, 0, 0, DUMMY_ITF_CLASS, DUMMY_ITF_SUBCLASS, 0, 0

#define GAMEPAD_CONFIG_DESC(itfNum, strIdx, endpt) \
    TUD_HID_DESCRIPTOR(itfNum, strIdx, HID_ITF_PROTOCOL_NONE, sizeof(desc_hid_report), endpt, GAMEPAD_REPORT_SIZE, 1)

// Only doing transfer at full speed since each file will only be about 128KB, max of 8 files
#define MSC_DESCRIPTOR() TUD_MSC_DESCRIPTOR(ITF_NUM_MSC, 8, EPOUT_MSC, EPIN_MSC, 64)

#define CDC_DESCRIPTOR() TUD_CDC_DESCRIPTOR(ITF_NUM_CDC, 9, EPIN_CDC_NOTIF, 8, EPOUT_CDC, EPIN_CDC, 64)

#define WEBUSB1_DESCRIPTOR() TUD_VENDOR_DESCRIPTOR(ITF_NUM_WEBUSB1, 10, EPOUT_WEBUSB1, EPIN_WEBUSB1, 64)

#define WEBUSB2_DESCRIPTOR() TUD_VENDOR_DESCRIPTOR(ITF_NUM_WEBUSB2, 11, EPOUT_WEBUSB2, EPIN_WEBUSB2, 64)

// This is setup with the maximum amount of data needed for the description, and it is updated in
// tud_descriptor_configuration_cb() before being sent to the USB host
uint8_t desc_configuration[] =
{
    CONFIG_HEADER(MAX_NUMBER_OF_USB_GAMEPADS, true, true),

    // *************************************************************************
    // * Gamepad Descriptors                                                   *
    // *************************************************************************

    GAMEPAD_CONFIG_DESC(0, PLAYER_TO_STR_IDX(0), EPIN_GAMEPAD1),
    GAMEPAD_CONFIG_DESC(1, PLAYER_TO_STR_IDX(1), EPIN_GAMEPAD2),
    GAMEPAD_CONFIG_DESC(2, PLAYER_TO_STR_IDX(2), EPIN_GAMEPAD3),
    GAMEPAD_CONFIG_DESC(3, PLAYER_TO_STR_IDX(3), EPIN_GAMEPAD4),

    // *************************************************************************
    // * Storage Device Descriptor                                             *
    // *************************************************************************

    MSC_DESCRIPTOR(),

    // *************************************************************************
    // * Communication Device Descriptor  (for debug messaging)                *
    // *************************************************************************

    CDC_DESCRIPTOR(),

    // *************************************************************************
    // * WebUSB                                                                *
    // *************************************************************************

    WEBUSB1_DESCRIPTOR(),
    WEBUSB2_DESCRIPTOR()
};

TU_VERIFY_STATIC(
    sizeof(desc_configuration) == GET_CONFIG_LEN(MAX_NUMBER_OF_USB_GAMEPADS, true, true),
    "Incorrect size"
);

static uint8_t append_dummy_itf(uint8_t* dest, uint8_t itfNum)
{
    const uint8_t dummyConfig[] = {
        DUMMY_ITF_DESCRIPTOR(itfNum)
    };

    // This ensures that the size of desc_configuration is large enough to accommodate the dummy interface descriptor in
    // place of the HID, CDC, or MSC descriptors
    static_assert(sizeof(dummyConfig) == DUMMY_ITF_DESC_LEN, "Incorrect dummy interface descriptor size");
    static_assert(DUMMY_ITF_DESC_LEN <= TUD_HID_DESC_LEN, "Dummy interface descriptor must be <= HID descriptor length");
    static_assert((DUMMY_ITF_DESC_LEN * 2) <= TUD_CDC_DESC_LEN, "Dummy interface descriptor must be <= CDC descriptor length");
    static_assert(DUMMY_ITF_DESC_LEN <= TUD_MSC_DESC_LEN, "Dummy interface descriptor must be <= MSC descriptor length");

    memcpy(dest, dummyConfig, sizeof(dummyConfig));
    return sizeof(dummyConfig);
}

// Invoked when received GET CONFIGURATION DESCRIPTOR
// Application return pointer to descriptor
// Descriptor contents must exist long enough for transfer to complete
uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void) index; // for multiple configurations

    // Build the config based on number of players
    uint32_t offset = 0;

    uint8_t header[] = {
        CONFIG_HEADER(numberOfGamepads, is_usb_cdc_en(), is_usb_msc_en())
    };
    memcpy(&desc_configuration[offset], header, sizeof(header));
    offset += sizeof(header);

    for (uint8_t i = 0; i < MAX_NUMBER_OF_USB_GAMEPADS; ++i)
    {
        if (enabledGamepads[i])
        {
            uint8_t gpConfig[] = {
                GAMEPAD_CONFIG_DESC(i, PLAYER_TO_STR_IDX(i), player_to_epin(i))
            };
            memcpy(&desc_configuration[offset], gpConfig, sizeof(gpConfig));
            offset += sizeof(gpConfig);
        }
        else
        {
            offset += append_dummy_itf(&desc_configuration[offset], ITF_NUM_GAMEPAD(i));
        }
    }

    if (is_usb_msc_en())
    {
        uint8_t mscConfig[] = {
            MSC_DESCRIPTOR()
        };
        memcpy(&desc_configuration[offset], mscConfig, sizeof(mscConfig));
        offset += sizeof(mscConfig);
    }
    else
    {
        offset += append_dummy_itf(&desc_configuration[offset], ITF_NUM_MSC);
    }

    if (is_usb_cdc_en())
    {
        uint8_t cdcConfig[] = {
            CDC_DESCRIPTOR()
        };
        memcpy(&desc_configuration[offset], cdcConfig, sizeof(cdcConfig));
        offset += sizeof(cdcConfig);
    }
    else
    {
        // The CDC interface consists of two interfaces: the control interface and the data interface.
        // We need to append dummy interfaces for both.
        offset += append_dummy_itf(&desc_configuration[offset], ITF_NUM_CDC);
        offset += append_dummy_itf(&desc_configuration[offset], ITF_NUM_CDC_DATA);
    }

    uint8_t webusbConfig[] = {
        WEBUSB1_DESCRIPTOR(),
        WEBUSB2_DESCRIPTOR()
    };
    memcpy(&desc_configuration[offset], webusbConfig, sizeof(webusbConfig));
    offset += sizeof(webusbConfig);

    return desc_configuration;
}

//--------------------------------------------------------------------+
// Dummy Interface Driver
//--------------------------------------------------------------------+

// TinyUSB requires a class driver to claim every interface in the configuration. This one claims the dummy
// interfaces, which have no endpoints and do nothing.

static void dummy_itf_init(void) {}

static bool dummy_itf_deinit(void) { return true; }

static void dummy_itf_reset(uint8_t rhport) { (void) rhport; }

static uint16_t dummy_itf_open(uint8_t rhport, const tusb_desc_interface_t* desc_itf, uint16_t max_len)
{
    (void) rhport;
    (void) max_len;
    TU_VERIFY(
        desc_itf->bInterfaceClass == DUMMY_ITF_CLASS &&
        desc_itf->bInterfaceSubClass == DUMMY_ITF_SUBCLASS &&
        desc_itf->bNumEndpoints == 0,
        0
    );
    return sizeof(tusb_desc_interface_t);
}

static bool dummy_itf_control_xfer_cb(uint8_t rhport, uint8_t stage, const tusb_control_request_t* request)
{
    if (stage != CONTROL_STAGE_SETUP)
    {
        return true;
    }

    // Only the default alternate setting exists
    if (
        request->bmRequestType_bit.type == TUSB_REQ_TYPE_STANDARD &&
        request->bRequest == TUSB_REQ_SET_INTERFACE &&
        request->wValue == 0
    )
    {
        return tud_control_status(rhport, request);
    }

    return false;
}

static bool dummy_itf_xfer_cb(uint8_t rhport, uint8_t ep_addr, xfer_result_t result, uint32_t xferred_bytes)
{
    (void) rhport;
    (void) ep_addr;
    (void) result;
    (void) xferred_bytes;
    return true;
}

static const usbd_class_driver_t dummy_itf_driver = {
    .name = "DUMMY",
    .init = dummy_itf_init,
    .deinit = dummy_itf_deinit,
    .reset = dummy_itf_reset,
    .open = dummy_itf_open,
    .control_xfer_cb = dummy_itf_control_xfer_cb,
    .xfer_cb = dummy_itf_xfer_cb,
    .sof = NULL
};

const usbd_class_driver_t* usbd_app_driver_get_cb(uint8_t* driver_count)
{
    *driver_count = 1;
    return &dummy_itf_driver;
}

//--------------------------------------------------------------------+
// BOS Descriptor
//--------------------------------------------------------------------+

/* Microsoft OS 2.0 registry property descriptor
Per MS requirements https://msdn.microsoft.com/en-us/library/windows/hardware/hh450799(v=vs.85).aspx
device should create DeviceInterfaceGUIDs. It can be done by driver and
in case of real PnP solution device should expose MS "Microsoft OS 2.0
registry property descriptor". Such descriptor can insert any record
into Windows registry per device/configuration/interface. In our case it
will insert "DeviceInterfaceGUIDs" multistring property.

GUID is freshly generated and should be OK to use.

https://developers.google.com/web/fundamentals/native-hardware/build-for-webusb/
(Section Microsoft OS compatibility descriptors)
*/

#define BOS_TOTAL_LEN      (TUD_BOS_DESC_LEN + TUD_BOS_WEBUSB_DESC_LEN + TUD_BOS_MICROSOFT_OS_DESC_LEN)

#define MS_OS_20_DESC_LEN 0x152
#define MS_OS_20_FN1_LEN 0xA0
#define MS_OS_20_FN2_LEN 0xA0

// BOS Descriptor is required for webUSB
uint8_t const desc_bos[] =
{
  // total length, number of device caps
  TUD_BOS_DESCRIPTOR(BOS_TOTAL_LEN, 2),

  // Vendor Code, iLandingPage
  TUD_BOS_WEBUSB_DESCRIPTOR(VENDOR_REQUEST_WEBUSB, 1),

  // Microsoft OS 2.0 descriptor
  TUD_BOS_MS_OS_20_DESCRIPTOR(MS_OS_20_DESC_LEN, VENDOR_REQUEST_MICROSOFT)
};

uint8_t const * tud_descriptor_bos_cb(void)
{
  return desc_bos;
}


uint8_t const desc_ms_os_20[] =
{
  // Set header: length, type, windows version, total length
  U16_TO_U8S_LE(0x000A), U16_TO_U8S_LE(MS_OS_20_SET_HEADER_DESCRIPTOR), U32_TO_U8S_LE(0x06030000), U16_TO_U8S_LE(MS_OS_20_DESC_LEN),

  // Configuration subset header: length, type, configuration index, reserved, configuration total length
  U16_TO_U8S_LE(0x0008), U16_TO_U8S_LE(MS_OS_20_SUBSET_HEADER_CONFIGURATION), 0, 0, U16_TO_U8S_LE(MS_OS_20_DESC_LEN-0x0A),


  // Function Subset header: length, type, first interface, reserved, subset length
  U16_TO_U8S_LE(0x0008), U16_TO_U8S_LE(MS_OS_20_SUBSET_HEADER_FUNCTION), ITF_NUM_WEBUSB1, 0, U16_TO_U8S_LE(MS_OS_20_FN1_LEN),

  // MS OS 2.0 Compatible ID descriptor: length, type, compatible ID, sub compatible ID
  U16_TO_U8S_LE(0x0014), U16_TO_U8S_LE(MS_OS_20_FEATURE_COMPATBLE_ID), 'W', 'I', 'N', 'U', 'S', 'B', 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // sub-compatible

  // MS OS 2.0 Registry property descriptor: length, type
  U16_TO_U8S_LE(MS_OS_20_FN1_LEN-0x08-0x14), U16_TO_U8S_LE(MS_OS_20_FEATURE_REG_PROPERTY),
  U16_TO_U8S_LE(0x0007), U16_TO_U8S_LE(0x002A), // wPropertyDataType, wPropertyNameLength and PropertyName "DeviceInterfaceGUIDs\0" in UTF-16
  'D', 0x00, 'e', 0x00, 'v', 0x00, 'i', 0x00, 'c', 0x00, 'e', 0x00, 'I', 0x00, 'n', 0x00, 't', 0x00, 'e', 0x00,
  'r', 0x00, 'f', 0x00, 'a', 0x00, 'c', 0x00, 'e', 0x00, 'G', 0x00, 'U', 0x00, 'I', 0x00, 'D', 0x00, 's', 0x00, 0x00, 0x00,
  U16_TO_U8S_LE(0x0050), // wPropertyDataLength
	//bPropertyData: “{31C4F7D3-1AF2-4AD0-B461-3A760CBBD4FB}”.
    // NOTE: DreamPicoPort-API looks for this class on Windows - DO NOT CHANGE.
    //       This interface must be be WinUSB compatible and link to the WebUSB parser.
  '{', 0x00, '3', 0x00, '1', 0x00, 'C', 0x00, '4', 0x00, 'F', 0x00, '7', 0x00, 'D', 0x00, '3', 0x00, '-', 0x00,
  '1', 0x00, 'A', 0x00, 'F', 0x00, '2', 0x00, '-', 0x00, '4', 0x00, 'A', 0x00, 'D', 0x00, '0', 0x00, '-', 0x00,
  'B', 0x00, '4', 0x00, '6', 0x00, '1', 0x00, '-', 0x00, '3', 0x00, 'A', 0x00, '7', 0x00, '6', 0x00, '0', 0x00,
  'C', 0x00, 'B', 0x00, 'B', 0x00, 'D', 0x00, '4', 0x00, 'F', 0x00, 'B', 0x00, '}', 0x00, 0x00, 0x00, 0x00, 0x00,


  // Function Subset header: length, type, first interface, reserved, subset length
  U16_TO_U8S_LE(0x0008), U16_TO_U8S_LE(MS_OS_20_SUBSET_HEADER_FUNCTION), ITF_NUM_WEBUSB2, 0, U16_TO_U8S_LE(MS_OS_20_FN2_LEN),

  // MS OS 2.0 Compatible ID descriptor: length, type, compatible ID, sub compatible ID
  U16_TO_U8S_LE(0x0014), U16_TO_U8S_LE(MS_OS_20_FEATURE_COMPATBLE_ID), 'W', 'I', 'N', 'U', 'S', 'B', 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // sub-compatible

  // MS OS 2.0 Registry property descriptor: length, type
  U16_TO_U8S_LE(MS_OS_20_FN2_LEN-0x08-0x14), U16_TO_U8S_LE(MS_OS_20_FEATURE_REG_PROPERTY),
  U16_TO_U8S_LE(0x0007), U16_TO_U8S_LE(0x002A), // wPropertyDataType, wPropertyNameLength and PropertyName "DeviceInterfaceGUIDs\0" in UTF-16
  'D', 0x00, 'e', 0x00, 'v', 0x00, 'i', 0x00, 'c', 0x00, 'e', 0x00, 'I', 0x00, 'n', 0x00, 't', 0x00, 'e', 0x00,
  'r', 0x00, 'f', 0x00, 'a', 0x00, 'c', 0x00, 'e', 0x00, 'G', 0x00, 'U', 0x00, 'I', 0x00, 'D', 0x00, 's', 0x00, 0x00, 0x00,
  U16_TO_U8S_LE(0x0050), // wPropertyDataLength
	//bPropertyData: “{1839576F-049E-43FF-88FE-20050045032E}”.
  '{', 0x00, '1', 0x00, '8', 0x00, '3', 0x00, '9', 0x00, '5', 0x00, '7', 0x00, '6', 0x00, 'F', 0x00, '-', 0x00,
  '0', 0x00, '4', 0x00, '9', 0x00, 'E', 0x00, '-', 0x00, '4', 0x00, '3', 0x00, 'F', 0x00, 'F', 0x00, '-', 0x00,
  '8', 0x00, '8', 0x00, 'F', 0x00, 'E', 0x00, '-', 0x00, '2', 0x00, '0', 0x00, '0', 0x00, '5', 0x00, '0', 0x00,
  '0', 0x00, '4', 0x00, '5', 0x00, '0', 0x00, '3', 0x00, '2', 0x00, 'E', 0x00, '}', 0x00, 0x00, 0x00, 0x00, 0x00
};

TU_VERIFY_STATIC(sizeof(desc_ms_os_20) == MS_OS_20_DESC_LEN, "Incorrect size");

//--------------------------------------------------------------------+
// String Descriptors
//--------------------------------------------------------------------+

// Serial is included in all product and interfaces to help link them together. This is because SDL doesn't always
// expose the serial number of a device, depending on the operating system it's run on.
#define DPP_BASE_PROD_DESC "DreamPicoPort-%s"

// Array of pointer to string descriptors
// In any of these, "%s" is replaced with the serial number
char const *string_desc_arr[] =
{
    (const char[]) {0x09, 0x04},    // 0: Supported language: English (0x0409)
    "OrangeFox86",                  // 1: Manufacturer
    DPP_BASE_PROD_DESC " v" DPP_RELEASE_VERSION_STR, // 2: Product
    "%s",                           // 3: Serial
    DPP_BASE_PROD_DESC " A",        // 4: Gamepad 1
    DPP_BASE_PROD_DESC " B",        // 5: Gamepad 2
    DPP_BASE_PROD_DESC " C",        // 6: Gamepad 3
    DPP_BASE_PROD_DESC " D",        // 7: Gamepad 4
    DPP_BASE_PROD_DESC " MSC",      // 8: Mass Storage Class
    DPP_BASE_PROD_DESC " CDC",      // 9: Communication Device Class
    DPP_BASE_PROD_DESC " Vendor",   // 10: WebUSB1 interface (for interfacing with emulators)
    DPP_BASE_PROD_DESC " WebUSB",   // 11: WebUSB2 interface (for configuring)
};

#define MAX_DESC_SIZE 64
static uint16_t _desc_str[MAX_DESC_SIZE] = {};

// Invoked when received GET STRING DESCRIPTOR request
// Application return pointer to descriptor, whose contents must exist long enough for transfer to complete
uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void) langid;

    uint8_t chr_count;
    char buffer[MAX_DESC_SIZE] = {0};

    if (index == 0) {
        memcpy(&_desc_str[1], string_desc_arr[0], 2);
        chr_count = 1;
    } else {
        // Convert ASCII string into UTF-16

        if (!(index < sizeof(string_desc_arr) / sizeof(string_desc_arr[0]))) return NULL;

        const char *str = string_desc_arr[index];

        if (index == PLAYER_TO_STR_IDX(0) && numberOfGamepads == 1)
        {
            // Special case - if there is only 1 controller in A, change the label
            str = DPP_BASE_PROD_DESC;
        }

        if (strstr(str, "%s"))
        {
            // String contains %s tag - replace with serial
            char serial[32];
            pico_get_unique_board_id_string(serial, sizeof(serial));
            snprintf(buffer, sizeof(buffer), str, serial);
            str = buffer;
        }

        // Cap at max char
        chr_count = strlen(str);
        if (chr_count > (MAX_DESC_SIZE - 1)) chr_count = (MAX_DESC_SIZE - 1);

        for (uint8_t i = 0; i < chr_count; i++) {
            _desc_str[1 + i] = str[i];
        }
    }

    // first byte is length (including header), second byte is string type
    _desc_str[0] = (TUSB_DESC_STRING << 8) | (2 * chr_count + 2);

    return _desc_str;
}
