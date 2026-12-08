#pragma once

#include <stdint.h>

/// Adresse MAC de la passerelle du TP, recopiée depuis la sortie « Output » de l'IHM (écriture hexadécimale)
static const uint8_t kGatewayMacAddress[6] = {0x90,0xDA,0x72,0x53,0x5D,0x08};
/// Canal Wi-Fi de la passerelle, affiché à côté de son adresse
constexpr uint8_t kWifiChannel = 1;

/// Nom du capteur : sensor_<lettre du groupe>, en minuscules, unique dans la classe
#define DEVICE_NAME "sensor_c"
