#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# Copyright (c) 2026 K2COP (JAF)
"""Builds JAF's web site: the installer and the Codeplug Editor for the radios JAF ships for, the manual and the radio
pages, in JAF's look (site/jaf/README.md).

    python3 site/jaf/build.py                          build/jaf-site/
    python3 site/jaf/build.py --serve                  build, then serve on http://localhost:8000 (WebUSB and Web
                                                       Serial need localhost or https)
    python3 site/jaf/build.py --out DIR --strict       fail on any warning

It runs RadioFoundry's generator (site/rfoundrysite) with JAF's templates, texts and stylesheet over it, the radios
in BOARDS only, and no build service: the installer installs the images the site carries (firmware/<board>/), which
this script packages from build/<board>/rfoundry_<board>.bin with tools/release.py. Nothing the pages do is sent to
RadioFoundry's servers (site.json has no API; static/js/flasher/dom.js).
"""
import argparse
import functools
import hashlib
import html
import http.server
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

from rfoundrysite import build as rfbuild, repo, tmpl  # noqa: E402

# the radios JAF is built and released for, in the order the site lists them
BOARDS = ("dm32", "dm36")
REPO_URL = "https://github.com/K2COP/JAF"
SITE_URL = "https://k2cop.github.io/JAF/"
ISSUES_URL = REPO_URL + "/issues"


def jaf_version():
	"""The release the site carries: the newest v* tag on HEAD's history (v0.8.0-beta)."""
	return repo.git("describe", "--tags", "--abbrev=0", "--match", "v[0-9]*.[0-9]*.[0-9]*", default="")


class Templates(tmpl.Templates):
	"""JAF's templates (site/jaf/templates) where it has one, RadioFoundry's otherwise."""

	def __init__(self, translate):
		super().__init__(repo.path("site", "templates"), translate)
		self.own = os.path.join(HERE, "templates")

	def source(self, name):
		if name not in self._cache:
			p = os.path.join(self.own, name + ".html")
			if os.path.isfile(p):
				with open(p, encoding="utf-8") as f:
					self._cache[name] = f.read()
		return super().source(name)


def catalog(dest):
	"""The English catalog the pages read: RadioFoundry's, with JAF for RadioFoundry where a text names the firmware,
	then site/jaf/i18n/en.json's texts over it. One language: the translations name RadioFoundry throughout."""
	os.makedirs(dest, exist_ok=True)
	with open(repo.path("site", "i18n", "en.json"), encoding="utf-8") as f:
		en = json.load(f)
	with open(os.path.join(HERE, "i18n", "en.json"), encoding="utf-8") as f:
		own = json.load(f)
	out = {k: (v.replace("RadioFoundry", "JAF") if isinstance(v, str) else v) for k, v in en.items()}
	out.update({k: v for k, v in own.items() if not k.startswith("_")})
	with open(os.path.join(dest, "en.json"), "w", encoding="utf-8") as f:
		json.dump(out, f, ensure_ascii=False, indent=1)
	with open(os.path.join(dest, "languages.json"), "w", encoding="utf-8") as f:
		json.dump({"default": "en", "languages": [{"code": "en", "name": "English", "dir": "ltr", "locale": "en-US"}]}, f)
	return dest


def package_firmware(dist, version, log):
	"""firmware/<board>/jaf-<board>-<version>.bin and .json for each radio, from its build: tools/release.py's image
	and manifest (which refuses an image with the codec in it), under JAF's names. {board: site.json bundled entry}"""
	if os.path.isdir(dist):
		shutil.rmtree(dist)
	raw = dist + "-raw"
	shutil.rmtree(raw, ignore_errors=True)
	out = {}
	for b in BOARDS:
		binary = repo.path("build", b, "rfoundry_%s.bin" % b)
		if not os.path.isfile(binary):
			raise repo.SourceError("%s is missing: build it first (make BOARD=%s)" % (binary, b))
		subprocess.run([sys.executable, repo.path("tools", "release.py"), "--board", b, "--version", version,
				"--bin", binary, "--out", raw], check=True, capture_output=True, text=True)
		name = "jaf-%s-%s" % (b, version)
		with open(os.path.join(raw, "rfoundry-%s-%s.json" % (b, version)), encoding="utf-8") as f:
			m = json.load(f)
		d = os.path.join(dist, b)
		os.makedirs(d)
		shutil.copy2(os.path.join(raw, m["image"]["file"]), os.path.join(d, name + ".bin"))
		m["image"]["file"] = name + ".bin"
		m["firmware"] = "JAF"
		with open(os.path.join(d, name + ".json"), "w", encoding="utf-8") as f:
			json.dump(m, f, indent=1)
		out[b] = {"name": "JAF %s" % version, "version": version, "image": "firmware/%s/%s.bin" % (b, name),
			  "manifest": "firmware/%s/%s.json" % (b, name), "notes": "%s/releases/tag/%s" % (REPO_URL, version),
			  "size": m["image"]["size"], "sha256": m["image"]["sha256"]}
		log("firmware: %s.bin (%d bytes)" % (name, m["image"]["size"]))
	shutil.rmtree(raw, ignore_errors=True)
	return out


class JafSite(rfbuild.Site):
	def __init__(self, out, strict=False, log=print):
		i18n_dir = catalog(repo.path("build", "jaf-site-i18n"))
		super().__init__(out, REPO_URL, "next", firmware=None, strict=strict, log=log, i18n_dir=i18n_dir)
		self.tpl = Templates(self.i18n.t)
		self.jaf_version = jaf_version()
		if not self.jaf_version:
			raise repo.SourceError("no v* release tag on this branch")
		self.bundled = {}

	@staticmethod
	def static_hash():
		"""The stamp on scripts and styles (Site.static_hash) over JAF's files too, so a change to site/jaf/static or
		its templates reaches a browser that cached the last build."""
		h = hashlib.sha256(rfbuild.Site.static_hash().encode())
		for dirpath, dirs, files in sorted(os.walk(HERE)):
			dirs[:] = sorted(d for d in dirs if d != "__pycache__")
			for f in sorted(files):
				with open(os.path.join(dirpath, f), "rb") as fh:
					h.update(f.encode() + fh.read())
		return h.hexdigest()[:10]

	def load(self):
		super().load()
		self.boards = sorted((b for b in self.boards if b["id"] in BOARDS), key=lambda b: BOARDS.index(b["id"]))
		self.planned = []

	def warn(self, msg):
		# JAF's own switches have no row in RadioFoundry's feature matrix (docs/feature-matrix.md): the features page
		# files them under Other, which is what the site wants
		if msg.startswith("feature ") and msg.endswith("has no row in docs/feature-matrix.md"):
			return
		super().warn(msg)

	def json_data(self):
		data = super().json_data()
		site = data["site.json"]
		site.update({"name": "JAF", "release": self.jaf_version, "beta": "", "bundled": self.bundled, "api": None,
			     "community": ISSUES_URL, "discord": ISSUES_URL})
		return data

	def nav(self, lang, home, current):
		items = [("flash", "flash/index.html"), ("codeplug", "codeplug/index.html"), ("guide", "guide/index.html"), ("radios", "radios/index.html"),
			 ("features", "features/index.html"), ("docs", "docs/user/index.html")]
		return "".join('<a href="%s%s"%s>%s</a>' % (home, href, ' aria-current="page"' if key == current else "",
							    html.escape(self.i18n.t(lang, "jaf.nav." + key)))
			       for key, href in items)

	def firmware_line(self, lang):
		rels = self.repo_url + "/releases"
		return '<a href="%s/tag/%s">%s</a> · <a href="%s">%s</a>' % (
			html.escape(rels), html.escape(self.jaf_version), html.escape(self.t(lang, "footer.firmware", version=self.jaf_version)),
			html.escape(rels), html.escape(self.t(lang, "footer.changelog")))

	def home(self, lang):
		dm32 = next(b for b in self.boards if b["id"] == "dm32")
		ctx = {"version": self.jaf_version, "version_line": self.t(lang, "jaf.home.version", version=self.jaf_version), "repo": self.repo_url, "radio_cards": "".join(self.jaf_radio_card(lang, b) for b in self.boards),
		       "hero_radio": "static/img/radios/dm32-jaf.svg"}
		self.drawn(dm32, dm32["frame_geometry"], 290 * dm32["frame_geometry"]["aspect"])
		for b in self.boards:
			self.drawn(b, b["frame_geometry"], 200 * b["frame_geometry"]["aspect"])
		self.page(lang, "index.html", self.t(lang, "jaf.home.title"), self.tpl.render("home", ctx, lang), "home",
			  description=self.t(lang, "site.tagline"))

	def guide_page(self, lang):
		"""The install guide (site/jaf/templates/guide.html): the installer's and the editor's steps, by their buttons."""
		self.page(lang, "guide/index.html", self.t(lang, "jaf.guide.title"), self.tpl.render("guide", {"repo": self.repo_url}, lang),
			  "guide", description=self.t(lang, "jaf.guide.description"), nav="guide")

	def jaf_radio_card(self, lang, b):
		status = "jaf.radio.status." + b["id"]
		return self.tpl.partial("jaf_radio_card", {
			"id": b["id"], "name": b["name"], "also": ", ".join(b["also"][:4]),
			"status": self.t(lang, status), "note": self.t(lang, "jaf.radio.note." + b["id"])}, lang)

	def hero_drawing(self):
		"""The DM-32UV's drawing with JAF Pro's caller card in its display (docs/jaf/jaf-pro-receiving.png, drawn at
		twice the screen's size), for the home page's hero."""
		dm32 = next(b for b in self.boards if b["id"] == "dm32")
		with open(repo.path("docs", "jaf", "jaf-pro-receiving.png"), "rb") as f:
			png = f.read()
		self.write("static/img/radios/dm32-jaf.svg", rfbuild.device.boot(dm32["render"], png))

	def write(self, rel, text):
		# a radio page shows JAF Pro's Home screen in the drawing's display, where RadioFoundry's shows its boot screen
		if rel.startswith("radios/") and not rel.endswith("index.html"):
			text = text.replace('static/img/screens/240x320i10x5/boot.png', 'static/jaf/img/jaf-pro-dual.png')
		super().write(rel, text)

	def social_card(self):
		"""The link preview image (og:image, 1200 x 630 at twice that): the wordmark, the headline and the DM-32UV
		showing a caller, on the radio's night blue. Its headline font is the site's own (static/fonts)."""
		dm32 = next(b for b in self.boards if b["id"] == "dm32")
		with open(repo.path("docs", "jaf", "jaf-pro-receiving.png"), "rb") as f:
			radio = rfbuild.device.boot(rfbuild.device.render(dm32, dm32["name"]), f.read())
		box, body = rfbuild.social.inner(radio)
		with open(os.path.join(HERE, "static", "img", "wordmark.svg"), encoding="utf-8") as f:
			wbox, word = rfbuild.social.inner(f.read())
		rh = 570
		rw = rh * box[2] / box[3]
		headline = self.t(self.i18n.default, "jaf.home.headline").split(". ", 1)
		lines = [headline[0] + ".", headline[1]] if len(headline) == 2 else headline
		text = "".join('<text x="70" y="%d" font-family="Saira Condensed" font-weight="700" font-size="104" fill="#f4f7fb">%s</text>'
			       % (300 + i * 104, html.escape(t)) for i, t in enumerate(lines))
		svg = ('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="1200" height="630" viewBox="0 0 1200 630">'
		       '<rect width="1200" height="630" fill="#020916"/>'
		       '<svg x="70" y="70" width="%g" height="84" viewBox="%s">%s</svg>%s'
		       '<text x="72" y="540" font-family="Saira Condensed" font-weight="600" font-size="38" fill="#c9bf9f">%s</text>'
		       '<svg x="%g" y="30" width="%g" height="%g" viewBox="%s">%s</svg>'
		       '<rect y="618" width="1200" height="12" fill="#c9bf9f"/></svg>') % (
			84 * wbox[2] / wbox[3], " ".join("%g" % v for v in wbox), word, text,
			html.escape(self.t(self.i18n.default, "jaf.home.for")),
			1200 - 90 - rw, rw, rh, " ".join("%g" % v for v in box), body)
		fonts = [os.path.join(HERE, "static", "fonts", n) for n in ("SairaCondensed-Bold.ttf", "SairaCondensed-SemiBold.ttf")]
		import resvg_py
		png = resvg_py.svg_to_bytes(svg_string=svg, width=1200 * rfbuild.social.ZOOM, font_files=fonts)
		with open(os.path.join(self.out, "static", "img", "social.png"), "wb") as f:
			f.write(bytes(png))

	def build(self):
		self.load()
		if os.path.isdir(self.out):
			shutil.rmtree(self.out)
		os.makedirs(self.out)
		self.docs = rfbuild.docsmod.Docs(self.repo_url, self.ref, self.i18n.codes, self.i18n.default)
		shutil.copytree(repo.path("site", "static"), os.path.join(self.out, "static"))
		shutil.copytree(os.path.join(HERE, "static"), os.path.join(self.out, "static", "jaf"))
		self.version_imports(os.path.join(self.out, "static", "js"))
		shutil.rmtree(os.path.join(self.out, "static", "img", "radios", "src"), ignore_errors=True)
		for b in self.boards:
			img = rfbuild.device.render(b, b["name"])
			self.write("static/img/radios/%s-frame.svg" % b["id"], img["frame"])
			b["frame_geometry"] = img["geometry"]
			b["render"] = img
			b["look_renders"] = {lk["id"]: rfbuild.device.render(b, lk["name"], lk["id"]) for lk in b["looks"]}
		self.social_card()
		self.tool = rfbuild.toolzip.write(os.path.join(self.out, "downloads"))
		self.bundled = package_firmware(os.path.join(self.out, "firmware"), self.jaf_version, self.log)
		for name, obj in self.json_data().items():
			self.write("data/" + name, json.dumps(obj, indent=1, ensure_ascii=False) + "\n")
		for lang in self.i18n.codes:
			self.docs_assets(lang)
			self.home(lang)
			self.guide_page(lang)
			self.radios_index(lang)
			for b in self.boards:
				self.radio_page(lang, b)
			self.screenshots_page(lang)
			self.features_page(lang)
			self.flash_page(lang)
			self.codeplug_page(lang)
			self.docs_pages(lang)
			self.not_found(lang)
		# every drawing shows JAF Pro's dual watch, the Home screen JAF starts on, in place of the boot screen
		with open(repo.path("docs", "jaf", "jaf-pro-dual.png"), "rb") as f:
			home_screen = f.read()
		for b in self.boards:
			drawn = lambda img: rfbuild.device.boot(img, home_screen)
			self.write("static/img/radios/%s.svg" % b["id"], drawn(b["render"]))
			for look, img in b["look_renders"].items():
				self.write("static/img/radios/%s-%s.svg" % (b["id"], look), drawn(img))
		self.hero_drawing()
		scales = self.shots.write(self.out)
		self.log("screenshots: " + ", ".join("%s x%d" % gk for gk in scales.items()))
		self.write(".nojekyll", "")
		self.check_screenshots()
		self.check_links()
		self.log("site: %s (%d warnings)" % (self.out, len(self.warnings)))
		if self.strict and self.warnings:
			raise repo.SourceError("%d warnings" % len(self.warnings))


def serve(out, port):
	handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=out)
	with http.server.ThreadingHTTPServer(("localhost", port), handler) as httpd:
		print("serving %s on http://localhost:%d/ (Ctrl-C stops)" % (out, port))
		httpd.serve_forever()


def main(argv=None):
	ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	ap.add_argument("--out", default=repo.path("build", "jaf-site"))
	ap.add_argument("--strict", action="store_true", help="fail on any warning")
	ap.add_argument("--serve", action="store_true", help="serve the site on localhost after building it")
	ap.add_argument("--port", type=int, default=8000)
	a = ap.parse_args(argv)
	# the production address, for link previews (og:url, og:image), and the help links every failure message gives
	rfbuild.SITE_URL = SITE_URL
	rfbuild.DISCORD_URL = rfbuild.COMMUNITY_URL = ISSUES_URL
	try:
		JafSite(a.out, strict=a.strict).build()
	except repo.SourceError as e:
		sys.exit("site/jaf/build.py: %s" % e)
	if a.serve:
		serve(a.out, a.port)


if __name__ == "__main__":
	main()
