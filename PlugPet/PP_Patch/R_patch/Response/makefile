response.dll: response.c ../../include/plugin_api.h ../../include/response_config.h config.rc response_config.json
	windres config.rc -O coff -o config.res
	gcc -std=c11 -Wall -Wextra -O2 -shared -static -I../../include response.c config.res -o $@
	@del /Q config.res
