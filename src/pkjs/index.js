var keys = require('message_keys');

Pebble.addEventListener('ready', function() {
  console.log('Take Your Pills PKJS ready (EVT_TYPE key=' + keys.EVT_TYPE + ')');
});
