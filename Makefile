.PHONY: build test demo probe clean baremetal
build:
	cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
	cmake --build build --parallel

test: build
	ctest --test-dir build --output-on-failure
	python3 -m unittest discover -s tests -p 'test_*.py' -v

demo: build
	./build/applehv-lab

probe: build
	./build/applehv-host-probe
	python3 -m applehv doctor

baremetal:
	python3 scripts/build_el2_probe.py

clean:
	cmake -E rm -rf build
