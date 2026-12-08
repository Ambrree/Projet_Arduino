# Capteur connecté — groupe C (`sensor_c`)

Capteur ESP32-C3 qui publie ses mesures sur le réseau MPS du TP et reçoit des commandes depuis sa tuile
dans l'IHM Godot.

- **Groupe** : C — Arthur Monet, Ambre Paulhac
- **Nom de l'appareil** : `sensor_c` (réglé uniquement dans `Boilerplate/config.h`)

## Contenu du dépôt

| Dossier | Contenu |
|---|---|
| `Boilerplate/` | Croquis Arduino prêt à compiler : `Boilerplate.ino` et `config.h` |
| `HMI/HMI/` | Projet Godot de l'IHM (`project.godot`) ; notre tuile est dans `tiles/sensor_boiler/` |
| `libraries/MPS/` | Bibliothèque MPS fournie |

Livrable 1 (mise en route) : tag `livrable_1`. Livrable 2 (version finale) : tag `livrable_2`.

## Matériel et câblage

Carte M5Stamp C3 (ESP32-C3), paquet de cartes *esp32 by Espressif Systems* 3.x, carte « ESP32C3 Dev Module ».

| Broche | Élément | Utilisation dans le croquis |
|---|---|---|
| G0 | Capteur DHT11 (précâblé) | Température et humidité, lues toutes les 2 s |
| G2 | LED RGB SK6812 intégrée | Allumage par `cmd_`, couleur par `set_` (`rgbLedWrite`) |
| G4 | Entrée analogique (ADC1), non câblée | Tension publiée toutes les 500 ms ; elle flotte, ce qui prouve que la lecture a bien lieu |

Le DHT11 est lu sans bibliothèque externe : le niveau bas de 20 ms qui le réveille est mené sur plusieurs
tours de `loop()` au lieu d'un `delay(20)`, et seule la lecture de la trame (environ 4 ms) se fait d'un bloc.

## Conventions

Celles du sujet, sans écart : `kSub…` pour les subjects, `PascalCase` pour les types (suffixe `Payload`),
`camelCase` pour le reste avec l'unité en fin de nom, `k…` pour les constantes en C++ ;
`UPPER_SNAKE_CASE` pour les constantes, `snake_case` pour le reste et préfixe `_` pour le privé en GDScript.

Tous les entiers sont en petit-boutiste (ordre de l'ESP32 et de `decode_*` dans Godot).

## Subjects

| Subject | Sens | ACK | Payload | Quand |
|---|---|---|---|---|
| `hb_sensor_c` | capteur → IHM | non | imposé par la bibliothèque | toutes les 1 s |
| `status_sensor_c_counter` | capteur → IHM | non | `CounterPayload`, 4 octets | toutes les 2 s, après un reset, à l'ouverture de session |
| `cmd_sensor_c_reset_counter` | IHM → capteur | oui | vide, 0 octet | clic sur « Reset » |
| `status_sensor_c_analog_voltage` | capteur → IHM | non | `AnalogVoltagePayload`, 2 octets | toutes les 500 ms, à l'ouverture de session |
| `status_sensor_c_climate` | capteur → IHM | non | `ClimatePayload`, 3 octets | après chaque mesure valide (2 s), à l'ouverture de session |
| `status_sensor_c_led_state` | capteur → IHM | non | `LedStatePayload`, 1 octet | après chaque `cmd_` de la LED, à l'ouverture de session |
| `cmd_sensor_c_turn_on_led` | IHM → capteur | oui | vide, 0 octet | clic sur « On » |
| `cmd_sensor_c_turn_off_led` | IHM → capteur | oui | vide, 0 octet | clic sur « Off » |
| `set_sensor_c_led_color` | IHM → capteur | oui | `LedColorPayload`, 3 octets | clic sur « Aléatoire » (couleur tirée par l'IHM) |
| `status_sensor_c_led_color` | capteur → IHM | non | `LedColorPayload`, 3 octets | après chaque `set_`, à l'ouverture de session |

Toute commande appliquée est confirmée par le `status_` correspondant ; la tuile ne met à jour son affichage
qu'à sa réception. Un message dont la taille n'est pas exactement celle indiquée est ignoré des deux côtés.
La couleur reçue par `set_sensor_c_led_color` est mémorisée et confirmée même LED éteinte ; elle s'affiche
au prochain allumage.

### `status_sensor_c_counter`

| Offset | Champ | Type | Unité | Taille |
|---|---|---|---|---|
| 0 | count | uint32_t | sans unité (nombre de périodes de 2 s) | 4 octets |

### `cmd_sensor_c_reset_counter`

Payload vide (0 octet). Remet `count` à 0.

### `status_sensor_c_analog_voltage`

| Offset | Champ | Type | Unité | Taille |
|---|---|---|---|---|
| 0 | voltageMilliVolts | uint16_t | millivolt | 2 octets |

### `status_sensor_c_climate`

| Offset | Champ | Type | Unité | Taille |
|---|---|---|---|---|
| 0 | temperatureCentiDegrees | int16_t | centième de degré Celsius (signé) | 2 octets |
| 2 | humidityPercent | uint8_t | pour cent d'humidité relative | 1 octet |

Exemple : 23,4 °C et 47 % donnent `temperatureCentiDegrees = 2340`, `humidityPercent = 47`.
Rien n'est publié tant qu'aucune mesure valide n'a été obtenue (DHT11 absent ou somme de contrôle fausse).

### `status_sensor_c_led_state`

| Offset | Champ | Type | Unité | Taille |
|---|---|---|---|---|
| 0 | isOn | uint8_t | booléen : 0 = éteinte, 1 = allumée | 1 octet |

### `cmd_sensor_c_turn_on_led`, `cmd_sensor_c_turn_off_led`

Payload vide (0 octet). Allument ou éteignent la LED ; la réponse est un `status_sensor_c_led_state`.

### `set_sensor_c_led_color` et `status_sensor_c_led_color`

| Offset | Champ | Type | Unité | Taille |
|---|---|---|---|---|
| 0 | red | uint8_t | sans unité (0 à 255) | 1 octet |
| 1 | green | uint8_t | sans unité (0 à 255) | 1 octet |
| 2 | blue | uint8_t | sans unité (0 à 255) | 1 octet |

Couleur au démarrage : blanc (255, 255, 255), LED éteinte.

## Tuile Godot

La tuile affiche le compteur, la tension en volts, la température en °C, l'humidité en %, l'état de la LED
et un aperçu de sa couleur. Quand le capteur est déconnecté (plus de heartbeat depuis 3,5 s, capteur
hors ligne ou passerelle perdue), les dernières valeurs restent visibles mais grisées et les boutons sont
désactivés ; tout revient à la reconnexion.
