
# ----------- release -----------
ifneq ($(findstring rel,$(MAKECMDGOALS)),)
ifeq ($(VER),)
$(error need VER)
endif
endif

include ../../config.mak

../../tools/textfilter: ../../tools/textfilter.c
	make -C ../../tools/ textfilter

readme.txt: ../../tools/textfilter ../base_readme.txt ../../ChangeLog
	../../tools/textfilter ../base_readme.txt $@ 3DS

# laid out to be extracted to the SD card root
rel: ../../PicoDrive.3dsx ../../PicoDrive.smdh readme.txt ../game_def.cfg
	mkdir -p out/3ds/picodrive/skin/
	cp $^ out/3ds/picodrive/
	cp ../../skin/* out/3ds/picodrive/skin/
	cd out && zip -9 -r ../../../PicoDrive-3ds-$(VER).zip *
	rm -rf out
