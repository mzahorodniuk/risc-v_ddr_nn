# Description: This file defines the DDR3 peripheral (MIG 7 Series channel of
#              the embedded profile, e.g. the Arty A7-35T DDR3L), modelled on
#              ddr4.py

from general.addr_range import Addr_Ranges
from general.error import Unsupported_Value_Error
from .peripheral import Peripheral
import re
import os
from pathlib import Path

# Like DDR4, a DDR3 channel has its own clock domain: the MIG's ui_clk
# (memory clock 325 MHz / PHY ratio 4 = 81.25 MHz, named 81 since clock domain
# names carry an integer frequency). The channel wrapper crosses from the main
# clock domain to ui_clk internally, so on the bus side it is attached to MBUS
# like any other slave. The domain is therefore fixed by the channel, and the
# value MBUS propagates from its .csv (RANGE_CLOCK_DOMAINS) is only checked.
class DDR3(Peripheral):
	def __init__(self, base_name: str, addr_ranges_list: Addr_Ranges, clock_domain: str, \
					   channel: int, father_bus_name: str):

		static_domain = f"DDR3CH_{channel}_81"
		static_frequency = 81

		super().__init__(base_name, addr_ranges_list, static_domain, static_frequency)
		self.IS_A_MEMORY = True
		self.IS_CLOCK_GENERATOR = True
		self.CHANNEL = channel

		# MBUS will propagate the clock domain from its .csv file (RANGE_CLOCK_DOMAINS)
		# so we need to enforce the correct value
		if(father_bus_name == "MBUS") and (clock_domain != static_domain):
			raise Unsupported_Value_Error("CLOCK_DOMAIN", clock_domain, [static_domain],
										  f"DDR3CH_{channel} was configured by MBUS with erroneous clock domain"
										  )

	def config_ip(self, root_path: str, **kwargs) -> None:
		# use channel number to find corresponding cache
		cache_name = f"xlnx_system_cache_ddr3ch{self.CHANNEL}"
		cache_path = os.path.join(root_path, cache_name, "config.tcl")
		cache_path = Path(cache_path)

		# a DDR3 channel is not required to have a cache (ENABLE_CACHE=0 in the
		# channel wrapper), so just return if the ip file isn't found
		try:
			text = cache_path.read_text()
		except:
			return

		base_hex = f"0x{self.get_base_addr():x}"
		# minus 1 because get_end_addr returns the first address OUTSIDE the range
		high_hex = f"0x{self.get_end_addr()-1:x}"

		# configure base and end addresses
		text = re.sub(
			r"(set CACHE_BASEADDR)\s*\{[^}]+\}",
			rf"\1 {{{base_hex}}}",
			text
		)

		text = re.sub(
			r"(set CACHE_HIGHADDR)\s*\{[^}]+\}",
			rf"\1 {{{high_hex}}}",
			text
		)

		cache_path.write_text(text)
