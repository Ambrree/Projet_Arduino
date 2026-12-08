## @file tile.gd
## @brief Tuile du capteur sensor_c : compteur, tension analogique, DHT11 et LED RGB intégrée.
##
## @details Le contrat de chaque subject (taille, offsets, unités) est décrit dans le README.md, à l'identique
## du croquis. L'affichage ne change qu'à la réception d'un status_ du capteur : les boutons envoient une
## commande et rien d'autre. Capteur déconnecté, les valeurs sont grisées et les commandes indisponibles.
extends Tile

# ---- CONSTANTES ----
const DEVICE_NAME = "sensor_c"
const SUB_HB = "hb_" + DEVICE_NAME
const SUB_STATUS_COUNTER = "status_" + DEVICE_NAME + "_counter"
const SUB_CMD_RESET_COUNTER = "cmd_" + DEVICE_NAME + "_reset_counter"
const SUB_STATUS_ANALOG_VOLTAGE = "status_" + DEVICE_NAME + "_analog_voltage"
const SUB_STATUS_CLIMATE = "status_" + DEVICE_NAME + "_climate"
const SUB_STATUS_LED_STATE = "status_" + DEVICE_NAME + "_led_state"
const SUB_CMD_TURN_ON_LED = "cmd_" + DEVICE_NAME + "_turn_on_led"
const SUB_CMD_TURN_OFF_LED = "cmd_" + DEVICE_NAME + "_turn_off_led"
const SUB_SET_LED_COLOR = "set_" + DEVICE_NAME + "_led_color"
const SUB_STATUS_LED_COLOR = "status_" + DEVICE_NAME + "_led_color"

## Délai sans heartbeat au-delà duquel le capteur est considéré comme bloqué (3,5 périodes de 1 s).
const HB_TIMEOUT_S := 3.5
## Durée d'allumage de l'icône de heartbeat à chaque réception.
const HB_BLINK_S := 0.5

## Contrat de status_counter : uint32_t count.
const COUNTER_PAYLOAD_SIZE := 4
const COUNT_OFFSET := 0
## Contrat de status_analog_voltage : uint16_t voltageMilliVolts.
const ANALOG_VOLTAGE_PAYLOAD_SIZE := 2
const VOLTAGE_OFFSET := 0
## Contrat de status_climate : int16_t temperatureCentiDegrees, uint8_t humidityPercent.
const CLIMATE_PAYLOAD_SIZE := 3
const TEMPERATURE_OFFSET := 0
const HUMIDITY_OFFSET := 2
## Contrat de status_led_state : uint8_t isOn (0 : éteinte, 1 : allumée).
const LED_STATE_PAYLOAD_SIZE := 1
const IS_ON_OFFSET := 0
const LED_ON := 1
## Contrat de set_led_color et status_led_color : uint8_t red, green, blue.
const LED_COLOR_PAYLOAD_SIZE := 3
const RED_OFFSET := 0
const GREEN_OFFSET := 1
const BLUE_OFFSET := 2

const MILLIVOLTS_PER_VOLT := 1000.0
const CENTI_DEGREES_PER_DEGREE := 100.0
## Teinte appliquée aux valeurs périmées (capteur déconnecté) : grisées par transparence.
const STALE_MODULATE := Color(1.0, 1.0, 1.0, 0.35)
## Valeur de _node_id tant que la passerelle n'a pas annoncé notre capteur.
const NO_NODE_ID := -1

# ---- VARIABLES ----
var _node_id: int = NO_NODE_ID
var _seconds_since_hb := INF
# Variable "_connected" avec setter personnalisé pour appeler la MAJ de l'UI au changement d'état
var _connected: bool = false:
	set(value):
		if value == _connected: return
		_connected = value
		if _connected:
			_on_sensor_connected()
		else:
			_on_sensor_disconnected()

## Éléments qui affichent une valeur du capteur : grisés quand elle n'est plus à jour.
@onready var _value_displays: Array[CanvasItem] = [
	%CounterLabel, %VoltageLabel, %TemperatureLabel, %HumidityLabel, %LedStateLabel, %LedColorRect,
]
## Boutons qui envoient une commande : indisponibles quand le capteur est déconnecté.
@onready var _command_buttons: Array[Button] = [
	%ResetButton, %LedOnButton, %LedOffButton, %RandomColorButton,
]


## Abonne la tuile (super), relie chaque bouton à sa commande et part de l'état « déconnecté ».
func _ready() -> void:
	super()
	%ResetButton.pressed.connect(func(): publish(SUB_CMD_RESET_COUNTER, PackedByteArray(), true))
	%LedOnButton.pressed.connect(func(): publish(SUB_CMD_TURN_ON_LED, PackedByteArray(), true))
	%LedOffButton.pressed.connect(func(): publish(SUB_CMD_TURN_OFF_LED, PackedByteArray(), true))
	%RandomColorButton.pressed.connect(_request_random_led_color)
	_set_controls_available(_connected)


## Liste des subjects reçus par la tuile : tous les status_ du capteur, plus son heartbeat.
func get_subscriptions() -> PackedStringArray:
	var subscriptions: PackedStringArray = []
	subscriptions.append(SUB_HB)
	subscriptions.append(SUB_STATUS_COUNTER)
	subscriptions.append(SUB_STATUS_ANALOG_VOLTAGE)
	subscriptions.append(SUB_STATUS_CLIMATE)
	subscriptions.append(SUB_STATUS_LED_STATE)
	subscriptions.append(SUB_STATUS_LED_COLOR)
	return subscriptions


## Source principale du node_id : la passerelle annonce le capteur par son nom dès son enregistrement,
## avant ses premières publications (dont l'état republié dans onSessionOpened côté Arduino).
func on_node_online(node_id: int, _mac_address: String, device_name: String) -> void:
	if device_name != DEVICE_NAME: return
	_node_id = node_id  # nouvel identifiant possible après un redémarrage du capteur
	%IDLabel.text = "node_id: %d" % _node_id


## Le capteur a quitté le réseau : ses valeurs deviennent périmées.
func on_node_offline(node_id: int, _reason_code: int) -> void:
	if node_id == _node_id: _connected = false


## Passerelle perdue : plus aucune nouvelle du capteur, et son identifiant pourra changer.
func on_gateway_reachability_changed(is_gateway_reachable: bool) -> void:
	if is_gateway_reachable: return
	_connected = false
	_node_id = NO_NODE_ID  # la passerelle peut redistribuer les identifiants en redémarrant


## Aiguille chaque message du capteur vers la fonction qui vérifie sa taille puis l'affiche.
func on_message(subject_name: String, source_id: int, payload: PackedByteArray) -> void:
	if subject_name == SUB_HB: _on_hb(source_id)
	if source_id != _node_id: return  # ne traiter que les messages de notre capteur
	match subject_name:
		SUB_STATUS_COUNTER: _show_counter(payload)
		SUB_STATUS_ANALOG_VOLTAGE: _show_analog_voltage(payload)
		SUB_STATUS_CLIMATE: _show_climate(payload)
		SUB_STATUS_LED_STATE: _show_led_state(payload)
		SUB_STATUS_LED_COLOR: _show_led_color(payload)


## Fait clignoter l'icône de heartbeat et détecte un capteur bloqué ou hors de portée.
func _process(delta: float) -> void:
	_seconds_since_hb += delta
	%HeartbeatIcon.state = _seconds_since_hb < HB_BLINK_S
	if _connected and _seconds_since_hb >= HB_TIMEOUT_S:
		_connected = false  # plus de heartbeat : code du capteur bloqué ou capteur hors de portée


## Capteur (re)connecté : identifiant affiché, valeurs et commandes de nouveau disponibles.
func _on_sensor_connected() -> void:
	%IDLabel.text = "node_id: %d" % _node_id
	%ConnectedIcon.state = true
	_set_controls_available(true)


## Capteur déconnecté : les dernières valeurs restent visibles mais grisées, les commandes sont bloquées.
func _on_sensor_disconnected() -> void:
	%IDLabel.text = "node_id: ∅"
	%ConnectedIcon.state = false
	_set_controls_available(false)


## Grise ou rétablit les valeurs affichées et active ou désactive les boutons de commande.
func _set_controls_available(is_available: bool) -> void:
	for value_display in _value_displays:
		value_display.modulate = Color.WHITE if is_available else STALE_MODULATE
	for command_button in _command_buttons:
		command_button.disabled = not is_available


## Traite un heartbeat : (re)connecte le capteur et relance la temporisation.
func _on_hb(source_id: int) -> void:
	# Secours si la tuile n'a pas vu on_node_online (IHM lancée après le capteur, par exemple)
	if _node_id == NO_NODE_ID: _node_id = source_id
	if source_id != _node_id: return
	_seconds_since_hb = 0.0
	_connected = true


## Tire une couleur vive au hasard et demande au capteur de l'appliquer ; l'aperçu attend son status_.
func _request_random_led_color() -> void:
	var color := Color.from_hsv(randf(), 1.0, 1.0)
	var payload := PackedByteArray()
	payload.resize(LED_COLOR_PAYLOAD_SIZE)
	payload.encode_u8(RED_OFFSET, color.r8)
	payload.encode_u8(GREEN_OFFSET, color.g8)
	payload.encode_u8(BLUE_OFFSET, color.b8)
	publish(SUB_SET_LED_COLOR, payload, true)


## Affiche le compteur confirmé par le capteur.
func _show_counter(payload: PackedByteArray) -> void:
	if payload.size() != COUNTER_PAYLOAD_SIZE: return
	%CounterLabel.text = "Compteur : %d" % payload.decode_u32(COUNT_OFFSET)


## Affiche la tension de la broche analogique, convertie de millivolts en volts.
func _show_analog_voltage(payload: PackedByteArray) -> void:
	if payload.size() != ANALOG_VOLTAGE_PAYLOAD_SIZE: return
	%VoltageLabel.text = "Tension : %.2f V" % (payload.decode_u16(VOLTAGE_OFFSET) / MILLIVOLTS_PER_VOLT)


## Affiche la température (centièmes de degré convertis en °C) et l'humidité mesurées par le DHT11.
func _show_climate(payload: PackedByteArray) -> void:
	if payload.size() != CLIMATE_PAYLOAD_SIZE: return
	var temperature_degrees := payload.decode_s16(TEMPERATURE_OFFSET) / CENTI_DEGREES_PER_DEGREE
	%TemperatureLabel.text = "Température : %.1f °C" % temperature_degrees
	%HumidityLabel.text = "Humidité : %d %%" % payload.decode_u8(HUMIDITY_OFFSET)


## Affiche l'état d'allumage réel de la LED.
func _show_led_state(payload: PackedByteArray) -> void:
	if payload.size() != LED_STATE_PAYLOAD_SIZE: return
	var is_on := payload.decode_u8(IS_ON_OFFSET) == LED_ON
	%LedStateLabel.text = "LED : allumée" if is_on else "LED : éteinte"


## Affiche la couleur réellement mémorisée par le capteur.
func _show_led_color(payload: PackedByteArray) -> void:
	if payload.size() != LED_COLOR_PAYLOAD_SIZE: return
	%LedColorRect.color = Color8(
		payload.decode_u8(RED_OFFSET), payload.decode_u8(GREEN_OFFSET), payload.decode_u8(BLUE_OFFSET)
	)
