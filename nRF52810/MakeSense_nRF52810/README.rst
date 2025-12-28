.. zephyr:code-sample:: MakeSense_nRF52810
   :name: MakeSense_nRF52810
   :relevant-api: gpio_interface

   Blink an LED forever using the GPIO API.

Overview
********

The MakeSense_nRF52810 sample blinks an LED forever using the :ref:`GPIO API <gpio_api>`.

The source code shows how to:

#. Get a pin specification from the :ref:`devicetree <dt-guide>` as a
   :c:struct:`gpio_dt_spec`
#. Configure the GPIO pin as an output
#. Toggle the pin forever

See :zephyr:code-sample:`pwm-blinky` for a similar sample that uses the PWM API instead.

.. _blinky-sample-requirements:

Requirements
************

Your board must:

#. Have an LED connected via a GPIO pin (these are called "User LEDs" on many of
   Zephyr's :ref:`boards`).
#. Have the LED configured using the ``led0`` devicetree alias.

Building and Running
********************

Build and flash MakeSense_nRF52810 as follows (for this repo's custom board):

Using the command line (west):

.. code-block:: console

   west build -b makesense_nrf52810/nrf52810 -d build_makesense --pristine
   west flash -d build_makesense

Using the VS Code nRF Connect extension:

#. Open the nRF Connect view.
#. Add a build configuration with Board target ``makesense_nrf52810/nrf52810``.
#. Build (pristine) and then Flash using that build configuration.

After flashing, the LED starts to blink.

Build errors
************

You will see a build error at the source code line defining the ``struct
gpio_dt_spec led`` variable if you try to build MakeSense_nRF52810 for an unsupported
board.

On GCC-based toolchains, the error looks like this:

.. code-block:: none

   error: '__device_dts_ord_DT_N_ALIAS_led_P_gpios_IDX_0_PH_ORD' undeclared here (not in a function)

Adding board support
********************

This repository uses a repo-local custom board definition (recommended) instead
of relying on a Nordic DK board + overlay.

To add/adjust board support, edit the custom board files under:

- ``boards/arm/makesense_nrf52810/makesense_nrf52810.dts`` (LEDs, pinmux, enabled peripherals)
- ``boards/arm/makesense_nrf52810/makesense_nrf52810_defconfig`` (board default Kconfig)
- ``boards/arm/makesense_nrf52810/Kconfig.makesense_nrf52810`` (SoC selection)

For example, LEDs are defined in the board DTS via the ``led0`` / ``led1`` aliases:

.. code-block:: DTS

   / {
   	aliases {
    		led0 = &myled0;
    	};

    	leds {
    		compatible = "gpio-leds";
    		myled0: led_0 {
    			gpios = <&gpio0 13 GPIO_ACTIVE_LOW>;
                };
    	};
   };

The above sets your board's ``led0`` alias to use pin 13 on GPIO controller
``gpio0``.

Tips:

- See :dtcompatible:`gpio-leds` for more information on defining GPIO-based LEDs
  in devicetree.

- If you're not sure what to do, check the devicetrees for supported boards which
  use the same SoC as your target. See :ref:`get-devicetree-outputs` for details.

- See :zephyr_file:`include/zephyr/dt-bindings/gpio/gpio.h` for the flags you can use
  in devicetree.

- If you are adding a *new* custom board, prefer creating a new board directory
   under ``boards/arm/<your_board>/`` and pointing the build to it via
   ``-b <your_board>/<qualifier>``.
