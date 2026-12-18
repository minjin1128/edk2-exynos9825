// Adapted from pinned Exynos9820WlanCx. See LICENSE-9820.txt.
#include "CxWin.h"
#include <ntstrsafe.h>
static const UCHAR CxCh24[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 };
static const UCHAR CxCh5[]  = { 36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140,
                                144, 149, 153, 157, 161, 165 };

NTSTATUS
CxSetCapabilities(WDFDEVICE device, BOOLEAN softwareOn, BOOLEAN psk)
{
    WIFI_DEVICE_CAPABILITIES   DevCaps;
    WIFI_STATION_CAPABILITIES  Sta;
    WIFI_BAND_CAPABILITIES     Bands;
    WIFI_BAND_INFO             BandInfo[2];
    WIFI_PHY_CAPABILITIES      Phys;
    WIFI_PHY_INFO              PhyInfo[5];
    WDI_CHANNEL_MAPPING_ENTRY  Map24[ARRAYSIZE(CxCh24)];
    WDI_CHANNEL_MAPPING_ENTRY  Map5[ARRAYSIZE(CxCh5)];
    WDI_PHY_TYPE               Phy24[] = { WDI_PHY_TYPE_HRDSSS, WDI_PHY_TYPE_ERP, WDI_PHY_TYPE_HT };
    WDI_PHY_TYPE               Phy5[]  = { WDI_PHY_TYPE_OFDM, WDI_PHY_TYPE_HT, WDI_PHY_TYPE_VHT };
    UINT32                     Width20 = 20;
    /* WPA2-Personal (CCMP) and open only: the OS supplicant runs the handshake; no WEP/TKIP/SAE/MFP claimed. */
    DOT11_AUTH_CIPHER_PAIR     Unicast[] = { { DOT11_AUTH_ALGO_80211_OPEN, DOT11_CIPHER_ALGO_NONE },
                                             { DOT11_AUTH_ALGO_RSNA_PSK, DOT11_CIPHER_ALGO_CCMP } };
    DOT11_AUTH_CIPHER_PAIR     McastMgmt[] = { { DOT11_AUTH_ALGO_80211_OPEN, DOT11_CIPHER_ALGO_NONE } };
    /* legacy rates in 500 kbit/s units (WiFiCx sample wifihal.cpp:470-476 uses the same unit) */
    static const UINT16        RatesB[]    = { 2, 4, 11, 22 };
    static const UINT16        RatesOfdm[] = { 12, 18, 24, 36, 48, 72, 96, 108 };
    ULONG                      I, K;
    NTSTATUS                   Status;
    static const struct { WDI_PHY_TYPE Type; BOOLEAN B; BOOLEAN Ofdm; } PhyRates[5] = {
        { WDI_PHY_TYPE_HRDSSS, TRUE, FALSE }, { WDI_PHY_TYPE_ERP, TRUE, TRUE }, { WDI_PHY_TYPE_OFDM, FALSE, TRUE },
        { WDI_PHY_TYPE_HT, FALSE, TRUE }, { WDI_PHY_TYPE_VHT, FALSE, TRUE } };

    WIFI_DEVICE_CAPABILITIES_INIT(&DevCaps);
    DevCaps.HardwareRadioState = TRUE;
    DevCaps.SoftwareRadioState = softwareOn;
    (VOID)RtlStringCbCopyA((NTSTRSAFE_PSTR)DevCaps.FirmwareVersion, sizeof(DevCaps.FirmwareVersion), "BCM4375 N976N");
    DevCaps.ActionFramesSupported = FALSE;
    DevCaps.NumRxStreams = 1;      /* conservative: no MIMO claim made from this driver (UNVERIFIED chain count) */
    DevCaps.NumTxStreams = 1;
    DevCaps.BluetoothCoexistenceSupport = WDI_BLUETOOTH_COEXISTENCE_UNKNOWN;
    Status = WifiDeviceSetDeviceCapabilities(device, &DevCaps);
    if (!NT_SUCCESS(Status)) {
        return Status;
    }

    WIFI_STATION_CAPABILITIES_INIT(&Sta);
    Sta.ScanSSIDListSize          = 1;     /* broadcast escan only (no directed probe for hidden SSIDs yet) */
    Sta.DesiredSSIDListSize       = 1;
    Sta.PrivacyExemptionListSize  = 1;
    Sta.KeyMappingTableSize       = 4;
    Sta.DefaultKeyTableSize       = 4;
    Sta.WEPKeyValueMaxLength      = 0;
    Sta.MaxNumPerSTA              = 4;
    Sta.NumSupportedUnicastAlgorithms       = psk ? ARRAYSIZE(Unicast) : 1;
    Sta.UnicastAlgorithmsList               = Unicast;
    Sta.NumSupportedMulticastDataAlgorithms = psk ? ARRAYSIZE(Unicast) : 1;
    Sta.MulticastDataAlgorithmsList         = Unicast;
    Sta.NumSupportedMulticastMgmtAlgorithms = ARRAYSIZE(McastMgmt);
    Sta.MulticastMgmtAlgorithmsList         = McastMgmt;
    Status = WifiDeviceSetStationCapabilities(device, &Sta);
    if (!NT_SUCCESS(Status)) {
        return Status;
    }

    for (I = 0; I < ARRAYSIZE(CxCh24); I++) {
        Map24[I].ChannelNumber          = CxCh24[I];
        Map24[I].ChannelCenterFrequency = 2407 + 5 * CxCh24[I];
    }
    for (I = 0; I < ARRAYSIZE(CxCh5); I++) {
        Map5[I].ChannelNumber          = CxCh5[I];
        Map5[I].ChannelCenterFrequency = 5000 + 5 * CxCh5[I];
    }
    RtlZeroMemory(BandInfo, sizeof(BandInfo));
    BandInfo[0].BandID              = WDI_BAND_ID_2400;
    BandInfo[0].BandState           = TRUE;
    BandInfo[0].NumValidPhyTypes    = ARRAYSIZE(Phy24);
    BandInfo[0].ValidPhyTypeList    = Phy24;
    BandInfo[0].NumValidChannelTypes = ARRAYSIZE(Map24);
    BandInfo[0].ValidChannelTypes   = Map24;
    BandInfo[0].NumChannelWidths    = 1;
    BandInfo[0].ChannelWidthList    = &Width20;
    BandInfo[1].BandID              = WDI_BAND_ID_5000;
    BandInfo[1].BandState           = TRUE;
    BandInfo[1].NumValidPhyTypes    = ARRAYSIZE(Phy5);
    BandInfo[1].ValidPhyTypeList    = Phy5;
    BandInfo[1].NumValidChannelTypes = ARRAYSIZE(Map5);
    BandInfo[1].ValidChannelTypes   = Map5;
    BandInfo[1].NumChannelWidths    = 1;
    BandInfo[1].ChannelWidthList    = &Width20;
    RtlZeroMemory(&Bands, sizeof(Bands));
    Bands.Size         = sizeof(Bands);
    Bands.NumBands     = ARRAYSIZE(BandInfo);
    Bands.BandInfoList = BandInfo;
    Status = WifiDeviceSetBandCapabilities(device, &Bands);
    if (!NT_SUCCESS(Status)) {
        return Status;
    }

    RtlZeroMemory(PhyInfo, sizeof(PhyInfo));
    for (I = 0; I < ARRAYSIZE(PhyRates); I++) {
        SIZE_T N = 0;

        PhyInfo[I].PhyType = PhyRates[I].Type;
        if (PhyRates[I].B) {
            for (K = 0; K < ARRAYSIZE(RatesB); K++, N++) {
                PhyInfo[I].DataRateList[N].DataRateFlag  = WDI_DATA_RATE_RX_RATE | WDI_DATA_RATE_TX_RATE;
                PhyInfo[I].DataRateList[N].DataRateValue = RatesB[K];
            }
        }
        if (PhyRates[I].Ofdm) {
            for (K = 0; K < ARRAYSIZE(RatesOfdm); K++, N++) {
                PhyInfo[I].DataRateList[N].DataRateFlag  = WDI_DATA_RATE_RX_RATE | WDI_DATA_RATE_TX_RATE;
                PhyInfo[I].DataRateList[N].DataRateValue = RatesOfdm[K];
            }
        }
        PhyInfo[I].NumberDataRateEntries = N;
    }
    RtlZeroMemory(&Phys, sizeof(Phys));
    Phys.Size         = sizeof(Phys);
    Phys.NumPhyTypes  = ARRAYSIZE(PhyInfo);
    Phys.PhyInfoList  = PhyInfo;
    Status = WifiDeviceSetPhyCapabilities(device, &Phys);

    return Status;
}

