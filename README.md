# retro_clock

![Clock screen](./clock.png "Clock screen")


A retro digital clock that uses NTP to keep time. It is configurable via a portal it exposes when you start it.

An article (somewhat out of date now) covering the code is provided [here](https://github.com/codewitch-honey-crisis/retro_clock/blob/main/article.md)

It was primarily designed for the TTGO T1 Display, but I will be adding support for more devices eventually.

## Using

Start the device

It will show you a QR code. Use your phone to connect to the QR provided access point.

The screen will change from "Connect" to "Configure" with a different QR code this time.

Use your phone to navigate to the link.

From there you can set the SSID, password, time zone and 24-hour/12-hour

Once configured the clock will boot into clock mode and attempt to sync.

You can reenter the configuration portal by using either one of the two buttons on the TTGO front panel.

![Connection screen](./connect.png "Connection screen")
![Configuration portal example](./web.jpg "Configuration Portal Example")


