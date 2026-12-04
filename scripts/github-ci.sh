#!/usr/bin/env bash

set -e

PARALLEL_MAKE=-j2  # runners have insufficient memory for -j4
PARALLEL_CTEST=-j4
PARALLEL_GCOVR=-j4

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

BUILDDIR=b
GCOVRDIR=c

do_experimental() {
	echo "do_experimental()"
	EXPERIMENTAL="-DEXPERIMENTAL=ON"
}

do_enable_python() {
	echo "do_enable_python()"
	PYTHON_DEFINE="-DENABLE_PYTHON=ON"
}

do_enable_libfive() {
	echo "do_enable_libfive()"
	LIBFIVE_DEFINE="-DENABLE_LIBFIVE=ON"
}

do_enable_occt() {
	echo "do_enable_occt()"
	OCCT_DEFINE="-DENABLE_OCCT=ON"
}

do_qt5() {
	echo "do_qt5()"
	QT="-DUSE_QT6=OFF"
}

do_qt6() {
	echo "do_qt6()"
	QT=""
}

do_build() {
	echo "do_build()"

	rm -rf "$BUILDDIR"
	mkdir "$BUILDDIR"
	(
		cd "$BUILDDIR"
		cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_UNITY_BUILD=OFF -DPROFILE=ON -DUSE_BUILTIN_OPENCSG=1 ${EXPERIMENTAL} ${PYTHON_DEFINE} ${LIBFIVE_DEFINE} ${OCCT_DEFINE} ${QT} .. && make $PARALLEL_MAKE
	)
	if [[ $? != 0 ]]; then
		echo "Build failure"
		exit 1
	fi
}

do_test_examples() {
	echo "do_test_examples()"
	CTEST_ARGS="-C Examples"
}

do_test() {
	echo "do_test()"

	(
		cd "$BUILDDIR"
		ctest $PARALLEL_CTEST $CTEST_ARGS
	)
	if [[ $? != 0 ]]; then
		echo "Test failure"
		exit 1
	fi
}

do_coverage() {
	echo "do_coverage()"

	rm -rf "$GCOVRDIR"
	mkdir "$GCOVRDIR"
	if ! (
		cd "$BUILDDIR"
		echo "Generating code coverage report..."
		if command -v uv >/dev/null 2>&1 \
			&& [[ -f "${REPO_ROOT}/.github/ci/openscad-coverage/pyproject.toml" ]]; then
			uv run --project "${REPO_ROOT}/.github/ci/openscad-coverage" gcovr \
				-r ../src CMakeFiles/OpenSCADLibInternal.dir $PARALLEL_GCOVR \
				--merge-mode-functions=merge-use-line-0 --html --html-details \
				--sort uncovered-percent -o coverage.html
		else
			gcovr -r ../src CMakeFiles/OpenSCADLibInternal.dir $PARALLEL_GCOVR \
				--merge-mode-functions=merge-use-line-0 --html --html-details \
				--sort uncovered-percent -o coverage.html
		fi
		mv coverage*.html ../"$GCOVRDIR"
		echo "done."
	); then
		echo "Coverage failure"
		exit 1
	fi
}

for func in "$@"; do
	"do_$func"
done

exit 0
