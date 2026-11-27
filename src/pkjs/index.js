// Settings and temperature for Cryptex. Weather comes from Open-Meteo (no API key needed).
var Clay = require('@rebble/clay');
var clayConfig = require('./config');
var clay = new Clay(clayConfig, null, { autoHandleEvents: false });

var ROWS_WITH_TEMPERATURE = [3, 8];   // temperature; battery and temperature
var ROW_DEFAULTS = { ROW_2: 1, ROW_4: 8 };   // keep in step with main.c

// Choices saved by the settings page.
function settings() {
  try {
    return JSON.parse(localStorage.getItem('clay-settings')) || {};
  } catch (e) {
    return {};
  }
}

function number(key, fallback) {
  var value = parseInt(settings()[key], 10);
  return isNaN(value) ? fallback : value;
}

function flag(key, fallback) {
  var value = settings()[key];
  if (value === undefined || value === null) return fallback;
  return (value === true || value === 1 || value === '1') ? 1 : 0;
}

// The highlight colour as 0xRRGGBB, however the settings page stored it.
function accent() {
  var value = settings().ACCENT;
  if (typeof value === 'number') return value;
  if (typeof value === 'string') {
    var parsed = parseInt(value.replace(/^(#|0x)/i, ''), 16);
    if (!isNaN(parsed)) return parsed;
  }
  return 0xFF0000;
}

// Only look up the location and weather when some row actually shows the temperature.
function temperatureShown() {
  return ['ROW_2', 'ROW_4'].some(function (key) { return ROWS_WITH_TEMPERATURE.indexOf(number(key, ROW_DEFAULTS[key])) >= 0; });
}

// Fahrenheit until Celsius is chosen.
function units() {
  return settings().UNITS === 'celsius' ? 'celsius' : 'fahrenheit';
}

var REQUEST_TIMEOUT_MS = 15000;
var RETRY_DELAY_MS = 60000;
var MAX_ATTEMPTS = 3;

function fetchWeather(lat, lon, attempt) {
  attempt = attempt || 1;
  // Two decimal places (~1 km) is plenty for weather and keeps the location coarse.
  var url = 'https://api.open-meteo.com/v1/forecast?latitude=' + lat.toFixed(2) +
    '&longitude=' + lon.toFixed(2) +
    '&current=temperature_2m&temperature_unit=' + units();

  function failed(why) {
    console.log('Weather ' + why + ' (attempt ' + attempt + ')');
    if (attempt < MAX_ATTEMPTS) {
      setTimeout(function () { fetchWeather(lat, lon, attempt + 1); }, RETRY_DELAY_MS);
    }
  }

  var xhr = new XMLHttpRequest();
  xhr.timeout = REQUEST_TIMEOUT_MS;
  xhr.onload = function () {
    var temperature;
    try {
      if (xhr.status !== 200) return failed('returned HTTP ' + xhr.status);
      temperature = Math.round(JSON.parse(xhr.responseText).current.temperature_2m);
      if (isNaN(temperature)) return failed('had no temperature');
    } catch (e) {
      return failed('parse failed: ' + e);
    }
    Pebble.sendAppMessage({ TEMPERATURE: temperature }, null, function () {
      console.log('Temperature could not be sent to the watch');
    });
  };
  xhr.onerror = function () { failed('request failed'); };
  xhr.ontimeout = function () { failed('request timed out'); };
  xhr.open('GET', url);
  xhr.send();
}

// Last successful location, used when the phone cannot get a fix.
function savedLocation() {
  try {
    var loc = JSON.parse(localStorage.getItem('last-location'));
    return loc && typeof loc.lat === 'number' && typeof loc.lon === 'number' ? loc : null;
  } catch (e) {
    return null;
  }
}

function updateWeather() {
  if (!temperatureShown()) return;
  navigator.geolocation.getCurrentPosition(
    function (pos) {
      var loc = { lat: pos.coords.latitude, lon: pos.coords.longitude };
      localStorage.setItem('last-location', JSON.stringify(loc));
      fetchWeather(loc.lat, loc.lon);
    },
    function (err) {
      var loc = savedLocation();
      console.log('Location failed: ' + err.message + (loc ? '; using last known location' : ''));
      if (loc) fetchWeather(loc.lat, loc.lon);
    },
    { timeout: 15000, maximumAge: 30 * 60 * 1000 }
  );
}

Pebble.addEventListener('ready', updateWeather);
Pebble.addEventListener('appmessage', updateWeather);

Pebble.addEventListener('showConfiguration', function () {
  Pebble.openURL(clay.generateUrl());
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!e || !e.response) return;
  clay.getSettings(e.response);   // saves the choices on the phone
  var message = {
    ROW_2: number('ROW_2', ROW_DEFAULTS.ROW_2),
    ROW_4: number('ROW_4', ROW_DEFAULTS.ROW_4),
    STYLE: number('STYLE', 0),
    DAY_FIRST: number('DAY_FIRST', 0),
    ANIMATE: flag('ANIMATE', 1),
    BT_ALERT: flag('BT_ALERT', 1),
    ACCENT: accent()
  };
  Pebble.sendAppMessage(message, updateWeather, function () {
    console.log('Settings could not be sent to the watch');
  });
});
