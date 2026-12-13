.. _fuel_gauge_api:

Fuel Gauge
##########

The fuel gauge subsystem exposes an API to uniformly access battery fuel gauge devices.

Basic Operation
***************

Properties
==========

Fundamentally, a property is a quantity that a fuel gauge device can measure.

Fuel gauges typically support multiple properties, such as temperature readings of the battery-pack
or present-time current/voltage.

Properties are fetched by the client one at a time using :c:func:`fuel_gauge_get_prop`, or fetched
in a batch using :c:func:`fuel_gauge_get_props`. Buffer properties, e.g. device name, are fetched by
using :c:func:`fuel_gauge_get_buffer_prop`.

Properties are set by the client one at a time using :c:func:`fuel_gauge_set_prop`, or set in a
batch using :c:func:`fuel_gauge_set_props`. Buffer properties, e.g. a battery configuration image,
are set by using :c:func:`fuel_gauge_set_buffer_prop`.


.. _fuel_gauge_capacity_units:

Capacity Units
==============

Charge and energy are separate quantities with separate properties. Each property has fixed units,
independent of the battery's current mode.

.. list-table:: Capacity property units
   :header-rows: 1

   * - Property
     - Field in :c:union:`fuel_gauge_prop_val`
     - Units
   * - :c:enumerator:`FUEL_GAUGE_FULL_CHARGE_CAPACITY_UAH`
     - ``full_charge_capacity_uah``
     - uAh
   * - :c:enumerator:`FUEL_GAUGE_REMAINING_CAPACITY_UAH`
     - ``remaining_capacity_uah``
     - uAh
   * - :c:enumerator:`FUEL_GAUGE_DESIGN_CAPACITY_MAH`
     - ``design_cap_mah``
     - mAh
   * - :c:enumerator:`FUEL_GAUGE_FULL_ENERGY_10_UWH`
     - ``full_energy_10_uwh``
     - 10 uWh
   * - :c:enumerator:`FUEL_GAUGE_REMAINING_ENERGY_10_UWH`
     - ``remaining_energy_10_uwh``
     - 10 uWh
   * - :c:enumerator:`FUEL_GAUGE_DESIGN_ENERGY_10_MWH`
     - ``design_energy_10_mwh``
     - 10 mWh

Full and remaining capacity fields are ``uint32_t``; design capacity fields are ``uint16_t``.
Design capacity uses a different scale from full and remaining capacity. Applications must account
for this difference when comparing them.

SBS capacity registers contain charge in mAh when ``CAPACITY_MODE`` (bit 15 of
:c:enumerator:`FUEL_GAUGE_SBS_MODE`) is clear, and energy in 10 mWh when it is set. The SBS and
BQ40Z50 drivers return ``-ENODATA`` when the requested quantity does not match the current mode.
Getters do not change the mode or convert charge to energy. The mode is read from the battery on
every capacity access, so each capacity read costs one additional register read. The mode check and
capacity read are serialized with mode writes through the same driver instance; they cannot
coordinate with an external bus master or other clients accessing the battery directly. Drivers that
cannot report the requested quantity return ``-ENOTSUP``.

For SBS, full and remaining capacity register values are multiplied by 1000, giving uAh for charge
or 10 uWh for energy. Design capacity retains the register scale of mAh or 10 mWh. Other SBS
properties, such as AtRate and RemainingCapacityAlarm, retain their mode-dependent units.

The native Linux driver reads charge and energy from separate power-supply attributes. Linux
reports charge in uAh and energy in uWh. Conversion to the units above truncates any fractional
reported unit and returns ``-ERANGE`` if the converted value cannot fit its field. Missing
attributes return ``-ENOTSUP``; ``-ENODATA`` from the power supply is preserved.

The deprecated ``FUEL_GAUGE_FULL_CHARGE_CAPACITY`` and ``FUEL_GAUGE_REMAINING_CAPACITY`` names and
corresponding union fields remain aliases for the charge-only properties and fields. They do not
select a quantity based on the current mode. ``FUEL_GAUGE_DESIGN_CAPACITY`` and ``design_cap``
remain non-deprecated compatibility aliases for ``FUEL_GAUGE_DESIGN_CAPACITY_MAH`` and
``design_cap_mah``.

Battery Cutoff
==============

Many fuel gauges embedded within battery packs expose a register address that when written to with a
specific payload will do a battery cutoff. This battery cutoff is often referred to as ship, shelf,
or sleep mode due to its utility in reducing battery drain while devices are stored or shipped.

The fuel gauge API exposes battery cutoff with the :c:func:`fuel_gauge_battery_cutoff` function.

Caching
=======

The Fuel Gauge API explicitly provides no caching for its clients.


.. _fuel_gauge_api_reference:

API Reference
*************

.. doxygengroup:: fuel_gauge_interface
.. doxygengroup:: fuel_gauge_emulator_backend
