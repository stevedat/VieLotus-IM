# Fedora COPR `make_srpm` entry point for VieLotusIM (Sen Việt)
# Invoked by COPR as: make -f .copr/Makefile srpm outdir="<OUTDIR>" spec="<SPEC>"
SHELL := /bin/bash
.PHONY: srpm

SPEC_SRC ?= CrossPlatform/packaging/rpm/vielotus-source.spec
outdir ?= .

srpm:
	@set -euo pipefail; \
	command -v rpmbuild >/dev/null 2>&1 || dnf -y install rpm-build; \
	VERSION="$$(awk '/^Version:/ {print $$2; exit}' "$(SPEC_SRC)")"; \
	WORKDIR="$$(mktemp -d)"; \
	trap 'rm -rf "$$WORKDIR"' EXIT; \
	mkdir -p "$$WORKDIR/SOURCES" "$$WORKDIR/SPECS" "$$WORKDIR/SRPMS" "$(outdir)"; \
	cp "$(SPEC_SRC)" "$$WORKDIR/SPECS/vielotus.spec"; \
	TARBALL="$$WORKDIR/SOURCES/vielotus-$${VERSION}.tar.gz"; \
	TAG_URL="https://github.com/stevedat/VieLotus-IM/archive/refs/tags/v$${VERSION}.tar.gz"; \
	if command -v curl >/dev/null 2>&1 && curl -fsSL --max-time 60 "$$TAG_URL" -o "$$TARBALL" 2>/dev/null && gzip -t "$$TARBALL" >/dev/null 2>&1; then \
		echo "Fetched upstream GitHub tag tarball: v$${VERSION}.tar.gz"; \
	elif command -v git >/dev/null 2>&1 && git rev-parse --is-inside-work-tree >/dev/null 2>&1; then \
		git archive --format=tar.gz --prefix="VieLotus-IM-$${VERSION}/" HEAD > "$$TARBALL"; \
		echo "Built fallback git archive tarball from HEAD for $${VERSION}"; \
	else \
		echo "ERROR: Could not fetch $$TAG_URL and no git repository available" >&2; \
		exit 1; \
	fi; \
	rpmbuild -bs --define "_topdir $$WORKDIR" "$$WORKDIR/SPECS/vielotus.spec"; \
	cp -f "$$WORKDIR"/SRPMS/vielotus-*.src.rpm "$(outdir)/"; \
	ls -lh "$(outdir)"/vielotus-*.src.rpm
