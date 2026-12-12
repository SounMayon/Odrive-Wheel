using System;
using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;

namespace OdriveWheel.SimHubPlugin
{
    public partial class OdriveConfigWindow
    {
        private readonly CheckBox[] _hefButtons = new CheckBox[24];
        private TabItem _hefTab;
        private CheckBox _hefEnable;
        private CheckBox _hefInvert;
        private Button _hefReload;
        private Button _hefApply;
        private Button _hefApplySave;
        private TextBlock _hefStatus;
        private bool _hefSupported;
        private bool _hefGpioMode;
        private bool _hefBusy;
        private bool _hefConnected;
        private int _hefConnectGeneration = -1;

        internal bool T300Supported => _hefSupported;
        internal bool T300GpioMode => _hefGpioMode;
        internal CheckBox T300EnableControl => _hefEnable;
        internal CheckBox T300InvertControl => _hefInvert;
        internal CheckBox T300ButtonControl(int bit) => _hefButtons[bit];
        internal Button T300ApplyControl => _hefApply;
        internal TextBlock T300StatusControl => _hefStatus;

        private void BuildT300SettingsTab(int insertAt)
        {
            var stack = new StackPanel { Margin = new Thickness(16, 8, 16, 16) };
            stack.Children.Add(new TextBlock { Text = "3xHEF4021BT buttons", Style = (Style)FindResource("H2") });
            stack.Children.Add(new TextBlock
            {
                Text = "Configure GPIO 6 as 3xHEF4021BT in the web configurator first. Apply changes to RAM, then use Apply & Save to store them in the board EEPROM. "
                     + "EEPROM save is refused while the motor is active. The HEF4021 serial output is not tri-state: use a tri-state buffer on DATA, enabled only while PL is low, and keep PL high at idle before sharing AS5047P MISO.",
                Style = (Style)FindResource("Muted"),
                Margin = new Thickness(0, 0, 0, 8),
            });

            _hefEnable = new CheckBox { Content = "Enable register polling", Margin = new Thickness(0, 2, 0, 6) };
            _hefInvert = new CheckBox { Content = "Invert active level", Margin = new Thickness(0, 2, 0, 8) };
            stack.Children.Add(_hefEnable);
            stack.Children.Add(_hefInvert);

            var grid = new UniformGrid { Columns = 4, Margin = new Thickness(0, 2, 0, 8) };
            for (int bit = 0; bit < _hefButtons.Length; bit++)
            {
                var button = new CheckBox
                {
                    Content = "Button " + (bit + 1).ToString(CultureInfo.InvariantCulture) + " (bit " + bit.ToString(CultureInfo.InvariantCulture) + ")",
                    Margin = new Thickness(4, 3, 8, 3),
                };
                _hefButtons[bit] = button;
                grid.Children.Add(button);
            }
            stack.Children.Add(grid);

            var actions = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 2, 0, 6) };
            _hefReload = new Button { Content = "Reload", Style = (Style)FindResource("SecondaryButton") };
            _hefApply = new Button { Content = "Apply to RAM", Style = (Style)FindResource("SecondaryButton") };
            _hefApplySave = new Button { Content = "Apply & Save", Style = (Style)FindResource("SecondaryButton") };
            _hefReload.Click += async (s, e) => await ReloadT300SettingsAsync();
            _hefApply.Click += async (s, e) => await ApplyT300SettingsAsync(false);
            _hefApplySave.Click += async (s, e) => await ApplyT300SettingsAsync(true);
            actions.Children.Add(_hefReload);
            actions.Children.Add(_hefApply);
            actions.Children.Add(_hefApplySave);
            stack.Children.Add(actions);

            _hefStatus = new TextBlock { Text = "Not read yet.", Style = (Style)FindResource("Muted"), TextWrapping = TextWrapping.Wrap };
            stack.Children.Add(_hefStatus);

            _hefTab = new TabItem
            {
                Header = "3xHEF4021BT",
                Content = new ScrollViewer { VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Content = stack },
            };
            MainTabs.Items.Insert(insertAt, _hefTab);
            MainTabs.SelectionChanged += async (s, e) =>
            {
                if (ReferenceEquals(MainTabs.SelectedItem, _hefTab)) await ReloadT300SettingsAsync();
            };
            SetT300ControlsEnabled();
        }

        private void UpdateT300Connection(SerialStatus status)
        {
            if (status.ConnectGeneration == _hefConnectGeneration && status.IsConnected == _hefConnected) return;
            _hefConnectGeneration = status.ConnectGeneration;
            _hefConnected = status.IsConnected;
            if (!_hefConnected)
            {
                _hefSupported = false;
                _hefGpioMode = false;
                SetT300ControlsEnabled();
                if (_hefStatus != null) _hefStatus.Text = "Disconnected.";
                return;
            }
            _ = ReloadT300SettingsAsync();
        }

        private void SetT300ControlsEnabled()
        {
            bool editable = _hefSupported && _hefGpioMode && !_hefBusy && _hefConnected;
            if (_hefEnable != null) _hefEnable.IsEnabled = editable;
            if (_hefInvert != null) _hefInvert.IsEnabled = editable;
            foreach (var button in _hefButtons) if (button != null) button.IsEnabled = editable;
            if (_hefReload != null) _hefReload.IsEnabled = !_hefBusy && _hefConnected;
            if (_hefApply != null) _hefApply.IsEnabled = editable;
            if (_hefApplySave != null) _hefApplySave.IsEnabled = editable;
        }

        private async System.Threading.Tasks.Task ReloadT300SettingsAsync()
        {
            if (_hefBusy || _closed || !_serial.GetStatus().IsConnected) return;
            _hefBusy = true;
            SetT300ControlsEnabled();
            try
            {
                var status = await _parameters.ReadAsync("t300.status", FieldProtocol.Openffb,
                    CommandPriority.Interactive, _closing.Token);
                _hefSupported = status.IsOk;
                if (!_hefSupported)
                {
                    _hefGpioMode = false;
                    _hefStatus.Text = "Firmware does not support HEF4021BT.";
                    return;
                }

                var mode = await _parameters.ReadAsync("gpio.6.mode", FieldProtocol.Openffb,
                    CommandPriority.Interactive, _closing.Token);
                if (!mode.IsOk || !int.TryParse(mode.Value, NumberStyles.Integer, CultureInfo.InvariantCulture, out int modeValue))
                {
                    _hefGpioMode = false;
                    _hefStatus.Text = "Could not read GPIO 6 mode.";
                    return;
                }
                _hefGpioMode = modeValue == 4;

                var enabled = await _parameters.ReadAsync("t300.enable", FieldProtocol.Openffb,
                    CommandPriority.Interactive, _closing.Token);
                var mask = await _parameters.ReadAsync("t300.mask", FieldProtocol.Openffb,
                    CommandPriority.Interactive, _closing.Token);
                var invert = await _parameters.ReadAsync("t300.invert", FieldProtocol.Openffb,
                    CommandPriority.Interactive, _closing.Token);
                if (!enabled.IsOk || !mask.IsOk || !invert.IsOk
                    || !uint.TryParse(enabled.Value, NumberStyles.Integer, CultureInfo.InvariantCulture, out uint enabledValue)
                    || !TryParseT300Mask(mask.Value, out uint maskValue)
                    || !int.TryParse(invert.Value, NumberStyles.Integer, CultureInfo.InvariantCulture, out int invertValue))
                {
                    _hefStatus.Text = "Could not read HEF4021BT settings.";
                    return;
                }

                _hefEnable.IsChecked = enabledValue != 0;
                _hefInvert.IsChecked = invertValue != 0;
                for (int bit = 0; bit < _hefButtons.Length; bit++)
                    _hefButtons[bit].IsChecked = (maskValue & (1u << bit)) != 0;

                _hefStatus.Text = _hefGpioMode
                    ? status.Value + " | settings loaded from board RAM."
                    : status.Value + " | Set GPIO 6 to 3xHEF4021BT in the web configurator before applying."
                    ;
            }
            catch (Exception ex)
            {
                _log("HEF4021 reload: " + ex.Message);
                if (!_closed) _hefStatus.Text = "Read failed: " + ex.Message;
            }
            finally
            {
                _hefBusy = false;
                if (!_closed) SetT300ControlsEnabled();
            }
        }

        private async System.Threading.Tasks.Task ApplyT300SettingsAsync(bool save)
        {
            if (_hefBusy || _closed || !_hefSupported || !_serial.GetStatus().IsConnected) return;
            _hefBusy = true;
            bool reloadAfter = false;
            SetT300ControlsEnabled();
            try
            {
                var mode = await _parameters.ReadAsync("gpio.6.mode", FieldProtocol.Openffb,
                    CommandPriority.Interactive, _closing.Token);
                if (!mode.IsOk || mode.Value != "4")
                {
                    _hefStatus.Text = "GPIO 6 is not in 3xHEF4021BT mode. No settings were written.";
                    reloadAfter = true;
                    return;
                }

                uint mask = 0;
                for (int bit = 0; bit < _hefButtons.Length; bit++)
                    if (_hefButtons[bit].IsChecked == true) mask |= 1u << bit;

                var maskWrite = await _parameters.WriteAsync("t300.mask", "0x" + mask.ToString("X6", CultureInfo.InvariantCulture),
                    FieldProtocol.Openffb, CommandPriority.Interactive, _closing.Token);
                var invertWrite = maskWrite.IsOk
                    ? await _parameters.WriteAsync("t300.invert", _hefInvert.IsChecked == true ? "1" : "0",
                        FieldProtocol.Openffb, CommandPriority.Interactive, _closing.Token)
                    : maskWrite;
                var enableWrite = invertWrite.IsOk
                    ? await _parameters.WriteAsync("t300.enable", _hefEnable.IsChecked == true ? "1" : "0",
                        FieldProtocol.Openffb, CommandPriority.Interactive, _closing.Token)
                    : invertWrite;
                if (!maskWrite.IsOk || !invertWrite.IsOk || !enableWrite.IsOk)
                {
                    _hefStatus.Text = "Firmware rejected the settings; reading the board state again.";
                    reloadAfter = true;
                    return;
                }

                var maskRead = await _parameters.ReadAsync("t300.mask", FieldProtocol.Openffb,
                    CommandPriority.Interactive, _closing.Token);
                var invertRead = await _parameters.ReadAsync("t300.invert", FieldProtocol.Openffb,
                    CommandPriority.Interactive, _closing.Token);
                var enableRead = await _parameters.ReadAsync("t300.enable", FieldProtocol.Openffb,
                    CommandPriority.Interactive, _closing.Token);
                bool verified = maskRead.IsOk && invertRead.IsOk && enableRead.IsOk
                    && TryParseT300Mask(maskRead.Value, out uint readMask) && readMask == mask
                    && int.TryParse(invertRead.Value, NumberStyles.Integer, CultureInfo.InvariantCulture, out int readInvert)
                    && (readInvert != 0) == (_hefInvert.IsChecked == true)
                    && int.TryParse(enableRead.Value, NumberStyles.Integer, CultureInfo.InvariantCulture, out int readEnabled)
                    && (readEnabled != 0) == (_hefEnable.IsChecked == true);
                if (!verified)
                {
                    _hefStatus.Text = "Read-back did not match; the board state was not verified.";
                    reloadAfter = true;
                    return;
                }

                if (save)
                {
                    var saved = await _parameters.ExecOffbAsync("sys.save", CommandPriority.Interactive, _closing.Token);
                    _hefStatus.Text = saved.IsOk && saved.Value == "OK"
                        ? "Settings applied and saved to the board EEPROM."
                        : "Settings applied to RAM, but EEPROM save failed: " + (saved.Detail ?? saved.Value ?? saved.Status.ToString());
                }
                else
                {
                    _hefStatus.Text = "Settings applied and verified in RAM. Use Apply & Save to persist them.";
                }
            }
            catch (Exception ex)
            {
                _log("HEF4021 apply: " + ex.Message);
                reloadAfter = true;
                if (!_closed) _hefStatus.Text = "Apply failed: " + ex.Message;
            }
            finally
            {
                _hefBusy = false;
                if (!_closed)
                {
                    SetT300ControlsEnabled();
                    if (reloadAfter) await ReloadT300SettingsAsync();
                }
            }
        }

        private static bool TryParseT300Mask(string text, out uint mask)
        {
            mask = 0;
            if (text == null) return false;
            text = text.Trim();
            if (text.StartsWith("0x", StringComparison.OrdinalIgnoreCase)) text = text.Substring(2);
            return uint.TryParse(text, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out mask)
                && mask <= 0x00FFFFFFu;
        }
    }
}
