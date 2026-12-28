var Clay = require('@rebble/clay');
var clayConfig = require('./config');
var keys = require('message_keys');

var HA_URL_STORAGE_KEY = 'ha_webhook_url';
var HA_TIMEOUT_MS = 8000;

var EVENT_MAP = {
  1: 'dose_taken',
  2: 'dose_undone',
  3: 'blister_refilled'
};

var clay = new Clay(clayConfig, null, { autoHandleEvents: false });

function parseTimeToMinutes(value, fallback) {
  if (typeof value !== 'string') {
    return fallback;
  }
  var match = value.trim().match(/^(\d{1,2}):(\d{2})$/);
  if (!match) {
    return fallback;
  }
  var hours = parseInt(match[1], 10);
  var minutes = parseInt(match[2], 10);
  if (isNaN(hours) || isNaN(minutes) || hours < 0 || hours > 23 || minutes < 0 || minutes > 59) {
    return fallback;
  }
  return hours * 60 + minutes;
}

function getSetting(settings, key, fallback) {
  if (!settings || typeof settings[key] === 'undefined' || settings[key] === null) {
    return fallback;
  }
  var entry = settings[key];
  if (typeof entry === 'object' && typeof entry.value !== 'undefined') {
    return entry.value;
  }
  return entry;
}

function parseIntOrDefault(value, fallback) {
  if (typeof value === 'number' && !isNaN(value)) {
    return Math.round(value);
  }
  if (typeof value === 'string' && value.trim() !== '') {
    var parsed = parseInt(value.trim(), 10);
    if (!isNaN(parsed)) {
      return parsed;
    }
  }
  return fallback;
}

function getPayloadValue(payload, keyName) {
  if (!payload) {
    return undefined;
  }
  if (typeof payload[keyName] !== 'undefined') {
    return payload[keyName];
  }
  var numericKey = keys[keyName];
  if (typeof numericKey !== 'undefined') {
    if (typeof payload[numericKey] !== 'undefined') {
      return payload[numericKey];
    }
    var strKey = String(numericKey);
    if (typeof payload[strKey] !== 'undefined') {
      return payload[strKey];
    }
  }
  return undefined;
}

function sendHaSyncAck() {
  var ack = {};
  ack[keys.HA_SYNC_ACK] = 1;
  Pebble.sendAppMessage(
    ack,
    function() {
      console.log('HA_SYNC_ACK sent');
    },
    function(err) {
      console.log('Failed to send HA_SYNC_ACK: ' + JSON.stringify(err));
    }
  );
}

function isValidWebhookUrl(url) {
  return typeof url === 'string' && /^https?:\/\//i.test(url);
}

function postHomeAssistantWebhook(url, body) {
  if (!isValidWebhookUrl(url)) {
    console.log('Warning: Invalid HA webhook URL, skipping request');
    return;
  }

  try {
    var xhr = new XMLHttpRequest();
    xhr.open('POST', url, true);
    xhr.timeout = HA_TIMEOUT_MS;
    xhr.setRequestHeader('Content-Type', 'application/json');
    xhr.onload = function() {
      if (xhr.status >= 200 && xhr.status < 300) {
        console.log('HA webhook delivered: ' + body.event + ' (HTTP ' + xhr.status + ')');
        sendHaSyncAck();
      } else {
        console.log('HA webhook rejected: HTTP ' + xhr.status);
      }
    };
    xhr.onerror = function() {
      console.log('HA webhook network error');
    };
    xhr.ontimeout = function() {
      console.log('HA webhook timed out');
    };
    xhr.send(JSON.stringify(body));
  } catch (err) {
    console.log('HA webhook request error: ' + err);
  }
}

Pebble.addEventListener('ready', function() {
  console.log('Take Your Pills PKJS ready');
});

Pebble.addEventListener('showConfiguration', function() {
  Pebble.openURL(clay.generateUrl());
});

Pebble.addEventListener('webviewclosed', function(e) {
  if (!e || !e.response) {
    return;
  }

  var settings;
  try {
    settings = clay.getSettings(e.response, false);
  } catch (err) {
    console.log('Failed to parse Clay settings: ' + err);
    return;
  }

  var haUrlRaw = getSetting(settings, 'HA_WEBHOOK_URL', '');
  var haUrl = (typeof haUrlRaw === 'string') ? haUrlRaw.trim() : '';
  if (haUrl !== '' && !isValidWebhookUrl(haUrl)) {
    console.log('Warning: Invalid HA webhook URL configured');
  }
  localStorage.setItem(HA_URL_STORAGE_KEY, haUrl);

  var dict = {};
  dict[keys.CFG_DOSES_PER_DAY] = parseIntOrDefault(getSetting(settings, 'CFG_DOSES_PER_DAY', 2), 2);
  dict[keys.CFG_WAKE_DELAY_MIN] = parseIntOrDefault(getSetting(settings, 'CFG_WAKE_DELAY_MIN', 15), 15);
  dict[keys.CFG_INTERVAL_HOURS] = parseIntOrDefault(getSetting(settings, 'CFG_INTERVAL_HOURS', 12), 12);
  dict[keys.CFG_NIGHT_START_MIN] = parseTimeToMinutes(getSetting(settings, 'NIGHT_START_STR', '00:00'), 0);
  dict[keys.CFG_NIGHT_END_MIN] = parseTimeToMinutes(getSetting(settings, 'NIGHT_END_STR', '08:00'), 480);
  dict[keys.CFG_NIGHT_ADVANCE_MIN] = parseIntOrDefault(getSetting(settings, 'CFG_NIGHT_ADVANCE_MIN', 30), 30);
  dict[keys.CFG_DOUBLE_DOSE_GUARD_H] = parseIntOrDefault(getSetting(settings, 'CFG_DOUBLE_DOSE_GUARD_H', 4), 4);
  dict[keys.CFG_BLISTER_SIZE] = parseIntOrDefault(getSetting(settings, 'CFG_BLISTER_SIZE', 28), 28);
  dict[keys.CFG_BLISTER_LOW_THRESH] = parseIntOrDefault(getSetting(settings, 'CFG_BLISTER_LOW_THRESH', 4), 4);

  var remainingRaw = getSetting(settings, 'CFG_BLISTER_REMAINING', '');
  var remainingStr = (remainingRaw === null || typeof remainingRaw === 'undefined')
    ? ''
    : String(remainingRaw).trim();
  if (remainingStr !== '') {
    if (/^\d+$/.test(remainingStr)) {
      var remainingVal = parseInt(remainingStr, 10);
      if (remainingVal >= 0 && remainingVal <= 255) {
        dict[keys.CFG_BLISTER_REMAINING] = remainingVal;
      }
    }
  }

  Pebble.sendAppMessage(
    dict,
    function() {
      console.log('Settings sent to watch');
    },
    function(err) {
      console.log('Failed to send settings to watch: ' + JSON.stringify(err));
    }
  );

  if (remainingStr !== '') {
    clay.setSettings('CFG_BLISTER_REMAINING', '');
  }
});

Pebble.addEventListener('appmessage', function(e) {
  var payload = e && e.payload;
  var evtType = getPayloadValue(payload, 'EVT_TYPE');
  var eventName = EVENT_MAP[evtType];
  if (!eventName) {
    return;
  }

  var webhookUrl = (localStorage.getItem(HA_URL_STORAGE_KEY) || '').trim();
  if (!webhookUrl) {
    sendHaSyncAck();
    return;
  }

  var body = {
    event: eventName,
    timestamp: getPayloadValue(payload, 'EVT_TS') || 0,
    taken_today: getPayloadValue(payload, 'EVT_TAKEN_TODAY') || 0,
    doses_per_day: getPayloadValue(payload, 'EVT_DOSES_PER_DAY') || 0,
    blister_remaining: getPayloadValue(payload, 'EVT_BLISTER_REMAINING') || 0,
    blister_size: getPayloadValue(payload, 'EVT_BLISTER_SIZE') || 0,
    blister_low: Boolean(getPayloadValue(payload, 'EVT_BLISTER_LOW')),
    next_due: getPayloadValue(payload, 'EVT_NEXT_DUE') || 0
  };

  postHomeAssistantWebhook(webhookUrl, body);
});
