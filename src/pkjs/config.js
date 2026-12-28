module.exports = [
  {
    type: 'heading',
    defaultValue: 'Take Your Pills',
    size: 1
  },
  {
    type: 'section',
    items: [
      {
        type: 'heading',
        defaultValue: 'Tomas'
      },
      {
        type: 'slider',
        messageKey: 'CFG_DOSES_PER_DAY',
        defaultValue: 2,
        label: 'Tomas al día',
        min: 1,
        max: 4,
        step: 1
      },
      {
        type: 'slider',
        messageKey: 'CFG_WAKE_DELAY_MIN',
        defaultValue: 15,
        label: 'Retraso tras despertar (min)',
        min: 0,
        max: 120,
        step: 5
      },
      {
        type: 'slider',
        messageKey: 'CFG_INTERVAL_HOURS',
        defaultValue: 12,
        label: 'Intervalo entre tomas (horas)',
        min: 4,
        max: 24,
        step: 1
      },
      {
        type: 'slider',
        messageKey: 'CFG_DOUBLE_DOSE_GUARD_H',
        defaultValue: 4,
        label: 'Aviso de doble toma (horas)',
        min: 1,
        max: 12,
        step: 1
      }
    ]
  },
  {
    type: 'section',
    items: [
      {
        type: 'heading',
        defaultValue: 'Noche'
      },
      {
        type: 'input',
        messageKey: 'NIGHT_START_STR',
        defaultValue: '00:00',
        label: 'Inicio de noche',
        description: 'Formato HH:MM (ej. 00:00 o 23:30)',
        attributes: {
          type: 'text',
          placeholder: '00:00'
        }
      },
      {
        type: 'input',
        messageKey: 'NIGHT_END_STR',
        defaultValue: '08:00',
        label: 'Fin de noche',
        description: 'Formato HH:MM (ej. 08:00)',
        attributes: {
          type: 'text',
          placeholder: '08:00'
        }
      },
      {
        type: 'slider',
        messageKey: 'CFG_NIGHT_ADVANCE_MIN',
        defaultValue: 30,
        label: 'Adelanto antes de noche (min)',
        min: 0,
        max: 120,
        step: 5
      }
    ]
  },
  {
    type: 'section',
    items: [
      {
        type: 'heading',
        defaultValue: 'Blister'
      },
      {
        type: 'slider',
        messageKey: 'CFG_BLISTER_SIZE',
        defaultValue: 28,
        label: 'Tamaño del blister',
        min: 1,
        max: 90,
        step: 1
      },
      {
        type: 'input',
        messageKey: 'CFG_BLISTER_REMAINING',
        defaultValue: '',
        label: 'Pastillas restantes',
        description: 'Déjalo vacío para no cambiar el conteo actual del reloj',
        attributes: {
          type: 'number',
          min: 0,
          max: 255,
          placeholder: 'Sin cambios'
        }
      },
      {
        type: 'slider',
        messageKey: 'CFG_BLISTER_LOW_THRESH',
        defaultValue: 4,
        label: 'Aviso de stock bajo',
        min: 0,
        max: 14,
        step: 1
      }
    ]
  },
  {
    type: 'section',
    items: [
      {
        type: 'heading',
        defaultValue: 'Home Assistant (opcional)'
      },
      {
        type: 'input',
        messageKey: 'HA_WEBHOOK_URL',
        defaultValue: '',
        label: 'URL del webhook',
        description: 'URL del webhook de Home Assistant para registrar tomas y stock. Déjalo vacío para desactivar la sincronización.',
        attributes: {
          type: 'url',
          placeholder: 'https://mi-ha.local/api/webhook/...'
        }
      }
    ]
  },
  {
    type: 'submit',
    defaultValue: 'Guardar'
  }
];
