# retro_clock

![Clock screen](./clock.png "Clock screen")


A retro digital clock that uses NTP to keep time. It is configurable via a portal it exposes when you start it.

An article (somewhat out of date now) covering the code is provided [here](https://github.com/codewitch-honey-crisis/retro_clock/blob/main/article.md)

It was primarily designed for the TTGO T1 Display, but I will be adding support for more devices eventually.

## Using

Start the device

It will show you a QR code. Use your phone to connect to the QR provided access point.

The screen will change from "Connect" to "Configure" with a different QR code this time.

Most phones then show a "Sign in to network" notification, or open the configuration page by themselves. If yours doesn't, scan the second QR code to open the link.

The portal runs at `http://4.3.2.1`, which isn't a private address like `192.168.4.1` on purpose: Samsung phones (and other Android phones with the same option turned on) skip their captive portal check when its hostname resolves to a private address, so the sign-in notification would never appear. The portal network has no internet, so borrowing a public address does no harm. Build with `-DCAPTIVE_PORTAL_IP=192,168,4,1` to change it.

From there you can set the SSID, password, time zone and 24-hour/12-hour

Once configured the clock will boot into clock mode and attempt to sync.

You can reenter the configuration portal by using either one of the two buttons on the TTGO front panel.

![Connection screen](./connect.png "Connection screen")
![Configuration portal example](./web.jpg "Configuration Portal Example")


