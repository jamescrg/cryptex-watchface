var ROW_OPTIONS = [
  { label: 'Weekday and day (FR27)', value: '1' },
  { label: 'Date (11/27)', value: '2' },
  { label: 'Year (2026)', value: '7' },
  { label: 'Battery and temperature (8541)', value: '8' },
  { label: 'Temperature (0041)', value: '3' },
  { label: 'Battery (0085)', value: '5' },
  { label: 'Steps (8214)', value: '4' },
  { label: 'Random digits', value: '0' },
  { label: 'Blank', value: '6' }
];

module.exports = [
  { type: 'heading', defaultValue: 'Cryptex' },
  {
    type: 'section',
    items: [
      { type: 'heading', defaultValue: 'Rows' },
      { type: 'text', defaultValue: 'The middle row is always the time, and the half-hidden top and bottom rows are random digits. Choose what the rows either side of the time show. Battery digits are pale yellow, or orange at 30% and below.' },
      { type: 'select', messageKey: 'ROW_2', label: 'Above the time', defaultValue: '1', options: ROW_OPTIONS },
      { type: 'select', messageKey: 'ROW_4', label: 'Below the time', defaultValue: '8', options: ROW_OPTIONS }
    ]
  },
  {
    type: 'section',
    items: [
      { type: 'heading', defaultValue: 'Look' },
      {
        type: 'select',
        messageKey: 'STYLE',
        label: 'Time highlight',
        defaultValue: '0',
        options: [
          { label: 'None', value: '0' },
          { label: 'Solid bar', value: '1' },
          { label: 'Outline', value: '2' }
        ]
      },
      { type: 'color', messageKey: 'ACCENT', label: 'Highlight colour', defaultValue: 'FF0000', sunlight: true, capabilities: ['COLOR'] },
      { type: 'toggle', messageKey: 'ANIMATE', label: 'Spin columns when they change', defaultValue: true }
    ]
  },
  {
    type: 'section',
    items: [
      { type: 'heading', defaultValue: 'Details' },
      {
        type: 'select',
        messageKey: 'DAY_FIRST',
        label: 'Date order',
        defaultValue: '0',
        options: [
          { label: 'Month, day', value: '0' },
          { label: 'Day, month', value: '1' }
        ]
      },
      {
        type: 'select',
        messageKey: 'UNITS',
        label: 'Temperature units',
        defaultValue: 'fahrenheit',
        options: [
          { label: 'Fahrenheit', value: 'fahrenheit' },
          { label: 'Celsius', value: 'celsius' }
        ]
      },
      { type: 'toggle', messageKey: 'BT_ALERT', label: 'Warn when the phone disconnects', description: 'Buzzes and shows NOBT above the time.', defaultValue: true }
    ]
  },
  { type: 'submit', defaultValue: 'Save' }
];
