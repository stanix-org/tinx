#!/bin/sh

# tinx boostrap script

tinx_boostrap_project () {
	PROJECT="$1"
	GIT="$2"
	COMMIT="$3"
	PROJECT_SOURCE_DIR="$BOOSTRAP_DIR/$PROJECT"
	PROJECT_BUILD_DIR="$BOOSTRAP_DIR/build-$PROJECT"
	mkdir -p "$PROJECT_SOURCE_DIR"
	if ! test -d "$PROJECT_SOURCE_DIR/.git" ; then
       		 # just -b to avoid warning
        	git -C "$PROJECT_SOURCE_DIR" init -b master
    	fi

    	if git -C "$PROJECT_SOURCE_DIR" remote get-url origin 2>/dev/null >/dev/null ; then
		git -C "$PROJECT_SOURCE_DIR" remote set-url origin "$GIT"
	else
		git -C "$PROJECT_SOURCE_DIR" remote add origin "$GIT"
    	fi

	git -C "$PROJECT_SOURCE_DIR" fetch origin "$COMMIT"
	git -C "$PROJECT_SOURCE_DIR" checkout "$COMMIT"

	mkdir -p "$PROJECT_BUILD_DIR"
	(cd "$PROJECT_BUILD_DIR" && "$PROJECT_SOURCE_DIR/configure" --prefix="$BOOSTRAP_ENV")
	make -C "$PROJECT_BUILD_DIR"
	make -C "$PROJECT_BUILD_DIR" install
}

tinx_boostrap () {
	tinx_boostrap_project "libutils" "https://github.com/stanix-org/libutils" "d718745faaa78704e57ba7775420cc04c34b515a"
	tinx_boostrap_project "libtoml" "https://github.com/stanix-org/libtoml" "754a07da2a3dae81af73509083c1a0230f039bba"
	tinx_boostrap_project "tinx" "https://github.com/stanix-org/tinx" "f5b89a0200bb805d5271ade56efbe642bfff2fac"
	touch "$BOOSTRAP_DIR/.tinx-bootstrapped-$REVISION"
}

BUILD_DIR="$PWD"

NEXT_IS_BUILD="no"
for i in "$@" ; do
	if test "$NEXT_IS_BUILD" = "yes" ; then
		BUILD_DIR="$(realpath "$i")"
		NEXT_IS_BUILD="no"
		continue
	fi
	case "$i" in
		-C)
			NEXT_IS_BUILD="yes"
			;;
		-*)
			;;
		*)
			break
			;;
	esac
done

if test "$NEXT_IS_BUILD" = "yes" ; then
	echo "tinx : -C requires an argument" >&2
	exit 1
fi

BOOSTRAP_DIR="$BUILD_DIR/boostrap"
BOOSTRAP_ENV="$BOOSTRAP_DIR/env"
REVISION="1"
set -e

mkdir -p "$BOOSTRAP_ENV/lib" "$BOOSTRAP_ENV/bin" "$BOOSTRAP_ENV/include"
export PATH="$BOOSTRAP_ENV/bin:$PATH"
export LD_LIBRARY_PATH="$BOOSTRAP_ENV/lib:$LD_LIBRARY_PATH"
export LIBRARY_PATH="$BOOSTRAP_ENV/lib:$LIBRARY_PATH"
export CPATH="$BOOSTRAP_ENV/include:$CPATH"

if ! test -f "$BOOSTRAP_DIR/.tinx-bootstrapped" ; then
	tinx_boostrap
fi

# passthrough the arguments to the real tinx binary
tinx "$@"
