# Take Your Pills

Recordatorio nativo de medicación para **Pebble Time 2 (`emery`)** y **Pebble Round 2 (`gabbro`)** con worker en segundo plano, control de blister, historial de 3 días y sincronización opcional con Home Assistant.

## Capturas de pantalla

| Plataforma | Inicio | Historial (3 días) | Pantalla de aviso |
| --- | :---: | :---: | :---: |
| **Pebble Time 2 (`emery`)** | ![Inicio en emery](docs/screenshots/emery-main.png) | ![Historial en emery](docs/screenshots/emery-history.png) | ![Aviso en emery](docs/screenshots/emery-alert.png) |
| **Pebble Round 2 (`gabbro`)** | ![Inicio en gabbro](docs/screenshots/gabbro-main.png) | ![Historial en gabbro](docs/screenshots/gabbro-history.png) | ![Aviso en gabbro](docs/screenshots/gabbro-alert.png) |

## Qué hace

- **Avisos ligados a tu ritmo de sueño**: un worker en segundo plano escucha Pebble Health y programa la primera dosis tras despertarte (`15 min` por defecto; si no hay datos de sueño, usa el fin de la ventana nocturna). Las dosis siguientes se programan sumando el intervalo configurado (`12 h` por defecto).
- **Silencio nocturno y Quiet Time**: no vibra ni enciende la pantalla mientras duermes, en la ventana nocturna (`00:00` a `08:00`) ni durante Quiet Time (en Quiet Time pospone 10 min en silencio). Si una dosis cae dentro de la noche, la adelanta antes del inicio nocturno (`30 min` por defecto) siempre que respete el margen de doble toma.
- **Reintentos automáticos y posponer**: si ignoras un aviso durante 45 s o pulsas `BACK`, reintenta automáticamente con intervalos crecientes (`10`, `20`, `40` y `60 min` máximo) y vibración más fuerte. También puedes posponer manualmente (`15 min`, `30 min`, `1 h`, `2 h`).
- **Seguridad e historial**: historial de 3 días (`Hoy`, `Ayer`, `Anteayer`) con hora exacta y origen (`Desde aviso` o `Manual`), confirmación ante posible doble toma (menos de `4 h` desde la última) y opción para deshacer la última toma.
- **Control de blister**: lleva la cuenta de pastillas restantes (`28` por defecto) y destaca el aviso de compra cuando quedan `<= 4`.
- **Home Assistant opcional**: envía cada toma, anulación o reposición de blister a un webhook desde el teléfono. Si el móvil está sin conexión, reintenta en el siguiente evento o al abrir la app.

> **Límite de PebbleOS**: el reloj solo permite un background worker activo a la vez. Si otra app lanza su propio worker, al abrir *Take Your Pills* se reactiva automáticamente. También puedes revisar y reiniciar el estado en `Ajustes rápidos -> Worker 2º plano`.

## Controles en el reloj

### Pantalla de aviso (`PASTILLA`)

| Botón | Acción |
| --- | --- |
| `SELECT` (x2) | Primera pulsación arma **Confirmar** (5 s); segunda pulsación marca la dosis como **Tomada** con vibración de confirmación, descuenta 1 del blister y programa la siguiente |
| `UP` | Abrir selector **Posponer aviso** (`15 min`, `30 min`, `1 hora`, `2 horas`) |
| `DOWN` | Ir a **Inicio** (panel principal) |
| `BACK` o esperar 45 s | Si estaba armando confirmación, la cancela; si no, descarta y programa reintento automático (`10 / 20 / 40 / 60 min`) |

### Modo normal (`Inicio`)

La cabecera muestra las tomas de hoy (`Hoy X/Y`), la próxima hora prevista y el estado del blister (con aviso en rojo cuando el stock es bajo).

| Opción | Qué hace |
| --- | --- |
| **Tomar ahora** | Pide confirmación (con aviso extra si ya tomaste una dentro del margen de doble toma) y registra la dosis manual con vibración de confirmación |
| **Historial (3 días)** | Muestra las tomas de `Hoy`, `Ayer` y `Anteayer` con hora y origen |
| **Deshacer última toma** | Elimina la última toma registrada y suma 1 pastilla al blister tras confirmar |
| **Blister: X/Y** | Reinicia el contador al tamaño del blister (`Nuevo blister`) tras confirmar |
| **Ajustes rápidos** | `Pausar avisos hoy`, `Blister +1`, `Blister -1`, `Sumar blister (+N)`, estado/reinicio de `Worker 2º plano` y `Probar aviso` |

## Compilar, probar e instalar

### Requisitos

- Pebble Tool (`pebble`) y Pebble SDK 4.44 o superior.
- Compilador C en el host (`cc`) para los tests unitarios del planificador.
- `xvfb-run` para ejecutar los emuladores sin abrir ventanas (especialmente en sesiones Wayland).

### Compilar el `.pbw`

```bash
pebble build
```

Genera `build/takeYourPills.pbw` para `emery` y `gabbro`.

### Tests unitarios en C

```bash
cc -std=c99 -Wall -Wextra -Werror -Isrc/c/shared \
  src/c/shared/pill_scheduler.c tests/test_scheduler.c -o tests/test_runner \
  && ./tests/test_runner && rm -f tests/test_runner
```

### Probar en emulador (`emery` y `gabbro`)

En escritorios Wayland o entornos sin pantalla, desactiva `WAYLAND_DISPLAY` y usa `xvfb-run`. Cierra siempre el emulador con `pebble kill` antes de cambiar de plataforma y al terminar:

```bash
# Pebble Time 2 (emery)
env -u WAYLAND_DISPLAY xvfb-run -a pebble install --emulator emery
pebble kill

# Pebble Round 2 (gabbro)
env -u WAYLAND_DISPLAY xvfb-run -a pebble install --emulator gabbro
pebble kill
```

Si un emulador recién inicializado arranca en la esfera del reloj, entra en la aplicación enviando `select` dos veces:

```bash
pebble emu-button click select && sleep 1 && pebble emu-button click select
```

### Instalar en el reloj físico

1. En la app móvil de Pebble, activa **Dev Connection** (*Devices -> ⋮ -> Dev Connection*).
2. Inicia sesión una vez con `pebble login` si vas a usar CloudPebble.
3. Instala directamente desde tu equipo:

```bash
# A través de CloudPebble / Rebble
pebble install --cloudpebble --logs

# O por red local con la IP del teléfono
pebble install --phone <IP_DEL_TELEFONO> --logs
```

También puedes abrir o compartir el archivo `build/takeYourPills.pbw` directamente en el teléfono.

## Configuración en el teléfono (Clay)

Abre la rueda de ajustes de *Take Your Pills* en la app móvil de Pebble para configurar todos los parámetros:

| Sección | Opción | Defecto | Rango / formato |
| --- | --- | --- | --- |
| Tomas | Tomas al día | `2` | `1` a `4` |
| Tomas | Retraso tras despertar (min) | `15` | `0` a `120` (pasos de 5) |
| Tomas | Intervalo entre tomas (horas) | `12` | `4` a `24` |
| Tomas | Aviso de doble toma (horas) | `4` | `1` a `12` |
| Noche | Inicio de noche | `00:00` | `HH:MM` (admite cruce de medianoche, ej. `23:30`) |
| Noche | Fin de noche | `08:00` | `HH:MM` |
| Noche | Adelanto antes de noche (min) | `30` | `0` a `120` (pasos de 5) |
| Blister | Tamaño del blister | `28` | `1` a `90` |
| Blister | Pastillas restantes | `28` | `0` a `255` |
| Blister | Aviso de stock bajo | `4` | `0` a `14` |
| Home Assistant | URL del webhook | *(vacío)* | URL `POST` opcional; se guarda solo en el teléfono |

## Integración con Home Assistant

Si introduces una URL en **Home Assistant -> URL del webhook**, el teléfono envía un `POST` JSON cada vez que registras una toma, la deshaces o repones el blister:

```json
{
  "event": "dose_taken",
  "timestamp": 1798455764,
  "taken_today": 1,
  "doses_per_day": 2,
  "blister_remaining": 27,
  "blister_size": 28,
  "blister_low": false,
  "next_due": 1798498964
}
```

Valores posibles de `event`: `dose_taken`, `dose_undone`, `blister_refilled`.

### 1. Sensor por webhook (`configuration.yaml`)

Sustituye `take_your_pills_cambia_este_secreto` por un identificador largo y aleatorio, y pega en Clay la URL `https://<tu-ha>/api/webhook/take_your_pills_cambia_este_secreto` (cambia `local_only: false` a `true` si solo sincronizarás en tu red local):

```yaml
template:
  - trigger:
      - trigger: webhook
        webhook_id: take_your_pills_cambia_este_secreto
        allowed_methods:
          - POST
        local_only: false
    sensor:
      - name: "Pastillas tension"
        unique_id: take_your_pills_status
        icon: mdi:pill
        state: "{{ trigger.json.taken_today }}/{{ trigger.json.doses_per_day }}"
        attributes:
          last_event: "{{ trigger.json.event }}"
          taken_today: "{{ trigger.json.taken_today | int }}"
          doses_per_day: "{{ trigger.json.doses_per_day | int }}"
          blister_remaining: "{{ trigger.json.blister_remaining | int }}"
          blister_size: "{{ trigger.json.blister_size | int }}"
          blister_low: "{{ trigger.json.blister_low | bool }}"
          last_timestamp: "{{ trigger.json.timestamp | int }}"
          next_due: "{{ trigger.json.next_due | int }}"
```

### 2. Automatización para la lista de la compra (`automations.yaml`)

Se dispara una sola vez cuando `blister_low` pasa de `false` a `true`, evitando duplicados hasta que marques un nuevo blister en el reloj:

```yaml
- id: take_your_pills_blister_low_shopping
  alias: "Pastillas: añadir a lista de la compra si quedan pocas"
  mode: single
  triggers:
    - trigger: template
      value_template: "{{ state_attr('sensor.pastillas_tension', 'blister_low') == true }}"
  actions:
    - action: todo.add_item
      target:
        entity_id: todo.shopping_list
      data:
        item: >-
          Pastillas tensión (quedan {{ state_attr('sensor.pastillas_tension', 'blister_remaining') }})
```
