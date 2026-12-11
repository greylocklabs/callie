# Releasing Callie

Notes for the next release collect under `## Unreleased` at the top of `CHANGELOG.md` as changes
land, in words for the people using Callie; the app shows each release's section in "What's new?".
With everything for the release on `main`:

```sh
make release-dry minor   # what it would do, changing nothing
make release minor       # or patch or major; VERSION=1.2.3 names one
```

`make release` runs only on `main`, clean and level with `origin/main`. It dates the Unreleased
notes, or has `git cliff` draft them and opens `$EDITOR` to write them up when there are none. Then
it sets the version in `CMakeLists.txt`, `packaging/rpm/callie.spec`, `packaging/debian/changelog`
and the metainfo, whose release lists the notes' first-level points, runs `make check` and
`core/tooling/check-version.sh`, and asks before it commits `chore: release X.Y.Z`, tags `vX.Y.Z` and pushes both.
When `make check` fails, it puts the version back and leaves the notes under `## Unreleased`; notes
it drafted are then uncommitted, to commit and push before releasing again. The push goes straight
to `main`, which repository admins may do.

Pushing the tag runs the release workflow. It checks the versions again, builds the source tarball
and the `.deb`, `.rpm`, Arch and Manjaro packages, and publishes a GitHub release with the notes
from `CHANGELOG.md`. The Arch and Manjaro packages do not hold the release back: when one fails,
the release goes out without it, and an issue names the missing package. Once the build is fixed,
run the "Add Arch packages to a release" workflow with the release's tag to build the package and
attach it. The [Greylock Labs repository](https://github.com/greylocklabs/packages) picks the
packages up within the hour.

The packages take the Google OAuth client from the repository's `CALLIE_GOOGLE_CLIENT_ID` and
`CALLIE_GOOGLE_CLIENT_SECRET` Actions secrets, so the installed app can sign in. A tag build without
them fails rather than publish packages that cannot connect a Google account. The Microsoft app id
comes from the `CALLIE_MICROSOFT_CLIENT_ID` secret the same way; without it the packages build, and
only Microsoft accounts cannot connect. The Zoom app id comes from `CALLIE_ZOOM_CLIENT_ID`; without
it, Callie does not offer Zoom.

## AUR

`packaging/arch/` holds the PKGBUILDs: `callie` builds a release's tarball and `callie-git` builds
`main`. The release workflow's `arch` job, through core's `tooling/arch-package.sh`, fills in the
release's version and the tarball's checksum, builds `callie` against it with the Google client
from the Actions secrets, as the rpm and deb have it, and attaches the package to the release. It
also runs `callie-git`'s `prepare()` and `pkgver()`.

After the release, the `aur` job pushes both PKGBUILDs and their `.SRCINFO`, as the `arch` job
filled them in, to the AUR. It needs an AUR account's SSH key in the `AUR_SSH_PRIVATE_KEY` secret;
without it, it warns and skips. See
[greylocklabs/packages#11](https://github.com/greylocklabs/packages/issues/11). The AUR's copies
leave `_google_client_id` and `_google_client_secret` empty, so the client stays out of public
PKGBUILDs; an AUR build asks for a client to be set before it adds a Google account.

## Flatpak

`packaging/flatpak/org.callieapp.Callie.yml` is the manifest for Flathub, which builds and
publishes the Flatpak itself. The release workflow builds it and runs the tests in its sandbox. To
try one beside an installed Callie, build Callie Devel, with its own app id, folders and keyring
entries:

```sh
scripts/flatpak-devel.sh > packaging/flatpak/org.callieapp.Callie.Devel.yml
flatpak-builder --user --install --install-deps-from=flathub --force-clean build/flatpak \
    packaging/flatpak/org.callieapp.Callie.Devel.yml
flatpak run org.callieapp.Callie.Devel
```

Local builds have no Google client, so Google accounts cannot connect in them.
