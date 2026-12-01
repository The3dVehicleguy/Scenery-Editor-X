/**
 * -------------------------------------------------------
 * Scenery Editor X
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 * -------------------------------------------------------
 * xp_sign_kit.h
 * -------------------------------------------------------
 * Created: 30/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_apt.h"
#include "xp_obj8.h"
#include "xp_sign.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * A modular sign kit: a folder of OBJ8 pieces (glyph panels, fillers, housing frame pieces, end caps, supports) and
	 * a manifest, signkit.json, that says how a sign's text is laid out as pieces along the sign.
	 *
	 * Widths are counted in units; each sign size has its folder and the metres a unit is. A piece starts at its x = 0
	 * and covers `width` units towards +x with its face on +z; a back-face piece is the piece turned 180 degrees about
	 * +y. A face is a row of runs (GetSignRuns): each run is its colour's pads and caps around its glyphs, the glyphs
	 * spaced by the kit's spacing; the shorter face is filled with blank fillers; the frame series and its end caps run
	 * under both faces. Pads, gaps and blanks are filled with pieces of a filler series, largest first.
	 *
	 * Format 1 of signkit.json (unknown fields are ignored; every path is relative and '/' separated, and the folders
	 * and pieces are joined as <size folder>/<colour folder>/<piece>):
	 *
	 *   format 1, id (letters, digits . _ -, a name VFS::CheckPortableName accepts, as it names the kit's export
	 *   folder; never XPLANE_SIGN_KIT_ID in any case), name, kind "modular", author / notes (optional)
	 *   sizes        { "1".."5": { folder, unit (m), centreShorterFace (bool) } }
	 *   shorterFace  "start" | "end": where the shorter face's blank goes (reading order) unless its size centres it
	 *   loneEndPad   false: a run of one glyph that follows another run and ends a face gets no end pad
	 *   fillers      { name: [[piece, width], ...] }
	 *   blank        { folder, fillers }: what fills the shorter face
	 *   glyphs       { table: { glyph: [piece, width] or { piece, width } } }: glyph names as ParseSignText gives
	 *                them ("A", "^lu", "r2", "|", "_", "safety") or kit glyph names ("logo")
	 *   colors       { yellow | red | location | distance | fixed: { folder, glyphs (table), fillers, startPad, endPad,
	 *                gapBefore, gapAfter, innerPad, startCap / endCap ([piece, width]), widthExtra, gapAdjust,
	 *                joinPrevious, spacing } }
	 *   spacing      { defaultGap, left / right: { class: [glyph...] }, table: [[right class, left class, gap]] ("*"
	 *                is any glyph; ["*", "*", gap] is refused: that gap is defaultGap), pairs: [[first, second, gap]] }
	 *   frame        { pieces: [[piece, width], ...], end: piece }
	 *   support      { piece, spacing, inset, minCount, merge }: merge (default false) puts the supports in the
	 *                sign's object; otherwise each is placed as an object of its own
	 *   pads         { "1".."5": library path } (placed as separate objects; not part of the kit)
	 *   textures     { day, lit, normal, normalMetalness (bool) }: what every merged sign names (TEXTURE, TEXTURE_LIT,
	 *                TEXTURE_NORMAL, NORMAL_METALNESS), relative to the kit folder, whatever the pieces say (AEP's
	 *                RULES BaseTexture / LitTexture / NormalTexture). Optional: without it every piece must name the
	 *                same textures. Not looked for on disk (X-Plane reads the .dds of a .png's name).
	 *
	 * A size need not have every colour: a colour none of whose glyph pieces are in a size's folders isn't offered at
	 * that size (SignKitSize::colors), so distance pieces can be only in the distance sizes' folders. A colour that has
	 * any of its glyph pieces at a size needs all of its pieces there (glyphs, fillers, caps); a size that offers any
	 * colour needs its structural pieces (the blank fillers, the frame series and end cap, the support). A size that
	 * offers no colour, or a colour no size offers, keeps the kit from loading (LoadSignKit).
	 */

	/* @brief A piece of a kit and the units it advances the layout by (the art may overhang it). */
	struct SignKitPiece
	{
		std::string piece;				/* Inside its folder, '/' separated */
		float width = 0.0f;				/* Units */
	};

	/* @brief Where the blank of a sign's shorter face goes, in that face's reading order. */
	enum class SignKitPadSide : uint8_t
	{
		Start,
		End
	};

	/* @brief One sign size (apt.dat size codes 1 to 5). */
	struct SignKitSize
	{
		bool present = false;
		std::string folder;				/* Inside the kit folder; "" is the kit folder itself */
		float unit = 0.0f;				/* Metres per unit */
		bool centreShorterFace = false;	/* The shorter face is centred (its odd unit after it) */
		/* Indexed by SignColor: false where the colour's glyph pieces aren't in this size's folders (LoadSignKit);
		   ParseSignKit, which reads no files, leaves them all true. A colour is offered only where
		   SignKitColor::present too (SignKit::OffersColor). */
		std::array<bool, 5> colors = { true, true, true, true, true };
	};

	/* @brief How far apart two glyphs of a run are, in units. */
	struct SignKitSpacing
	{
		float defaultGap = 0.0f;
		std::map<std::string, std::string> left;	/* Glyph -> the spacing class of its left side */
		std::map<std::string, std::string> right;	/* Glyph -> the spacing class of its right side */
		/* (right class of the first glyph, left class of the second) -> gap; "*" stands for any glyph */
		std::map<std::pair<std::string, std::string>, float> table;
		std::map<std::pair<std::string, std::string>, float> pairs;	/* (first, second) glyph -> gap, before classes */

		/* @brief The gap between glyph first and the glyph second after it. */
		[[nodiscard]] float Gap(const std::string &first, const std::string &second) const;
	};

	/* @brief How a colour's runs are built (SignColor::Fixed: each symbol is a run of its own). */
	struct SignKitColor
	{
		bool present = false;
		std::string folder;				/* Inside the size folder; "" is the size folder itself */
		std::string glyphs;				/* Its glyph table */
		std::string fillers;			/* Its filler series (pads and gaps), in its folder; "" leaves them empty */
		float startPad = 0.0f;			/* Before a run that starts a face */
		float endPad = 0.0f;			/* After a run that ends a face */
		float gapBefore = 0.0f;			/* Before a run that follows another run */
		float gapAfter = 0.0f;			/* After a run that another run follows */
		float innerPad = 0.0f;			/* Between the caps and the glyphs */
		SignKitPiece startCap;			/* Empty piece: none */
		SignKitPiece endCap;
		float widthExtra = 0.0f;		/* Added to every glyph's width (a table shared with another colour) */
		float gapAdjust = 0.0f;			/* Added to every glyph pair gap, never below 0 */
		bool joinPrevious = false;		/* Butts against the run before it: no gap between them */
		std::optional<SignKitSpacing> spacing;	/* Replaces the kit's spacing in this colour */
	};

	/* @brief The posts a sign stands on. */
	struct SignKitSupport
	{
		bool present = false;
		std::string piece;				/* In the size folder, centred on its x = 0 */
		float spacing = 0.0f;			/* Units: the most two neighbouring supports are apart */
		float inset = 0.0f;				/* Units from each end of the faces to the outer supports */
		int minCount = 1;
		bool merge = false;				/* In the sign's object; false: each an object of its own (as AEP-Live) */
	};

	/**
	 * @brief The textures every merged sign of a kit names, whatever its pieces' own texture lines say (AEP-Live merges
	 * this way: its signs name AEP's RULES BaseTexture / LitTexture / NormalTexture).
	 */
	struct SignKitTextures
	{
		bool present = false;			/* False: the pieces' own textures, which must all be the same */
		std::string day;				/* TEXTURE, relative to the kit folder */
		std::string lit;				/* TEXTURE_LIT; "" for none */
		std::string normal;				/* TEXTURE_NORMAL; "" for none */
		bool normalMetalness = false;	/* NORMAL_METALNESS: the normal map's blue is metalness */
	};

	/* @brief A loaded sign kit. */
	struct SignKit
	{
		std::filesystem::path folder;	/* Where it was loaded from (empty for ParseSignKit) */
		int format = 1;
		std::string id;
		std::string name;
		std::string kind;				/* "modular" */
		std::string author;
		std::string notes;
		std::array<SignKitSize, 5> sizes;		/* Size code - 1 */
		std::array<SignKitColor, 5> colors;		/* Indexed by SignColor */
		std::map<std::string, std::map<std::string, SignKitPiece>> glyphTables;
		std::map<std::string, std::vector<SignKitPiece>> fillers;	/* Largest first */
		std::string blankFolder;		/* Inside the size folder */
		std::string blankFillers;		/* "" leaves the shorter face's blank empty */
		std::vector<SignKitPiece> frame;	/* Largest first; empty for no housing */
		std::string frameEnd;			/* In the size folder; its art extends to -x of its origin */
		SignKitPadSide shorterFace = SignKitPadSide::End;
		bool loneEndPad = true;
		SignKitSpacing spacing;
		SignKitSupport support;
		std::map<int, std::string> pads;	/* Size code -> library path of a ground pad */
		SignKitTextures textures;		/* The merged signs' textures, when the kit names them */

		/* @brief The kit's own glyph names (fixed when they are in the fixed colour's table). */
		[[nodiscard]] std::vector<SignKitGlyphName> GetGlyphNames() const;

		/**
		 * @brief Whether the kit has the size (1 to 5), describes the colour (SignColor::Fixed: symbols) and has the
		 * colour's pieces at that size.
		 */
		[[nodiscard]] bool OffersColor(int sizeCode, SignColor color) const;

		/* @brief Parser options that accept the kit's glyphs. */
		[[nodiscard]] SignParseOptions GetParseOptions() const;
	};

	/* @brief A kit, or every problem that kept it from loading. */
	struct SignKitLoadResult
	{
		std::optional<SignKit> kit;		/* Empty when there are errors */
		std::vector<std::string> errors;
	};

	/* @brief Reads a manifest's text; checks fields and paths but not that the files exist. Never throws. */
	SignKitLoadResult ParseSignKit(std::string_view json);

	/**
	 * @brief Reads <folder>/signkit.json and checks its piece files: which colours each size offers
	 * (SignKitSize::colors: those with any of their glyph pieces there), that every piece of an offered colour and the
	 * structural pieces of a size that offers any are there, that every size offers a colour and every colour is
	 * offered at a size. Never throws.
	 */
	SignKitLoadResult LoadSignKit(const std::filesystem::path &folder);

	/* @brief What a placed piece is for. */
	enum class SignKitPart : uint8_t
	{
		Face,							/* Glyphs, caps, pads and blanks of a face */
		Frame,							/* Housing pieces and their end caps */
		Support
	};

	/* @brief One piece of a laid out sign. */
	struct SignKitPlacement
	{
		std::string piece;				/* Relative to the kit folder, '/' separated */
		float x = 0.0f;					/* Metres along the sign where the piece's x = 0 goes */
		bool back = false;				/* Turned 180 degrees about +y (x -> x - px, z -> -z): it covers [x - w, x] */
		SignKitPart part = SignKitPart::Face;
		int glyph = -1;					/* A glyph's piece: its index in its face's glyphs; -1 for pads, caps, fillers,
										   blanks, frame and supports */
		float width = 0.0f;				/* Metres along the sign it advances the layout by (w above; its art may
										   overhang); 0 for frame end caps and supports */
	};

	/* @brief A sign laid out with a kit, centred on x = 0. */
	struct SignKitLayout
	{
		std::vector<SignKitPlacement> pieces;	/* Front face, back face, frame ends, frame, supports */
		float width = 0.0f;				/* Metres: the faces (the frame's end caps reach outside it) */
		std::vector<std::string> errors;	/* No pieces when there are any */
	};

	/* @brief Choices a sign may make over its kit's. */
	struct SignKitLayoutOptions
	{
		std::optional<SignKitPadSide> shorterFace;
	};

	/* @brief A row-20 sign's own choices (AptSign::kitPadding; Default leaves the kit's shorterFace). */
	SignKitLayoutOptions GetSignKitLayoutOptions(const AptSign &sign);

	/**
	 * @brief What tells a kit's merged sign objects apart: every sign of a kit with the same size, padding (resolved:
	 * the sign's own choice, else the kit's) and glyphs shows one object. The viewport and an export both key on it.
	 */
	struct KitSignKey
	{
		int size = 2;
		SignKitPadSide padding = SignKitPadSide::Start;
		std::string text;							/* WriteSignText of the sign parsed with the kit's options */

		/* @brief "<kit id>\n<size>\n<start|end>\n<text>": a map key for the signs of several kits. */
		[[nodiscard]] std::string ToString(std::string_view kitId) const;

		/* @brief "sign-<size>-<16 hex digits>.obj": FNV-1a 64 of "<start|end>\n<text>", the name an export writes. */
		[[nodiscard]] std::string GetObjectName() const;
	};

	/* @brief The key of the object a sign shows with a kit; `text` is the sign parsed with the kit's options. */
	KitSignKey MakeKitSignKey(const SignKit &kit, const AptSign &sign, const SignText &text);

	/**
	 * @brief Lays a sign out with a kit. Reading order is the viewer's: the front from -x to +x, the back from +x to
	 * -x. Text with errors, a size or colour the kit lacks (or a colour it has no pieces of at that size), or a glyph
	 * it can't show give errors and no pieces.
	 */
	SignKitLayout LayoutKitSign(const SignKit &kit, const SignText &text, int sizeCode);

	/* @brief LayoutKitSign with the sign's own choices. */
	SignKitLayout LayoutKitSign(const SignKit &kit, const SignText &text, int sizeCode,
		const SignKitLayoutOptions &options);

	/**
	 * @brief A LayoutKitSign error (or another message about a kit sign: a BuildKitSignObject warning, a flat view's
	 * error) naming the kit by the id signs use, as the viewport, the export and validation word it: "The kit can't
	 * show '.' in yellow" -> "kit 'x' can't show '.' in yellow", "The kit's ..." -> "kit 'x': its ...", anything else
	 * -> "kit 'x': ..." with a capitalised first word in lower case ("The sign text has errors: ..." -> "kit 'x': the
	 * sign text has errors: ..."; "GLOBAL_luminance ..." stays as it is).
	 */
	std::string DescribeKitLayoutError(std::string_view kitId, std::string message);

	/**
	 * @brief A BuildKitSignObject error as the viewport, the export and validation word it: "kit 'x': its pieces can't
	 * be merged: piece 'a.obj' ..." (the error's capitalised first word in lower case).
	 */
	std::string DescribeKitMergeError(std::string_view kitId, std::string error);

	/**
	 * @brief Whether LayoutKitSign can place a glyph in a colour at a size: the kit has that size, that colour
	 * (SignColor::Fixed: its symbols) and its pieces at that size (SignKit::OffersColor), and the glyph in that
	 * colour's glyph table. It says nothing about whether X-Plane's sign text allows the glyph in that colour
	 * (CanShowGlyph) or whether a whole sign fits the kit's fillers. False, and *why in LayoutKitSign's words ("The kit
	 * can't show '.' in yellow", "The kit has no red pieces at size 4"), when it can't.
	 */
	bool CanKitShowGlyph(const SignKit &kit, std::string_view name, SignColor color, int sizeCode,
		std::string *why = nullptr);

	// -------------------------------------------------------
	// Merged sign objects

	/**
	 * @brief A kit's pieces, each read once (LoadObj8 through the VFS, every path component matched case-insensitively
	 * so a kit made on Windows reads on Linux and macOS) and kept by kit folder and piece. A piece that can't be read,
	 * or that WriteObj8 wouldn't write (animation, manipulators, decals, lines, cockpit geometry, ...), is remembered
	 * with its error. The cache never notices a file changing: Clear() it to read the pieces again. Not thread safe:
	 * one cache per thread, or guard it.
	 */
	class SignKitPieceCache
	{
	public:
		/**
		 * @brief The parsed piece (relative to the kit folder, '/' separated); nullptr and *error when it can't be
		 * used. Pointers stay valid until Clear(). Never throws.
		 */
		const Obj8Data *Get(const SignKit &kit, const std::string &piece, std::string *error = nullptr);

		/* @brief Forgets every piece; pointers Get() returned become invalid. */
		void Clear();

		/* @brief Forgets the pieces of the kit in this folder (it is read again); their pointers become invalid. */
		void Forget(const std::filesystem::path &kitFolder);

		/* @brief Pieces read (or failed) so far. */
		[[nodiscard]] size_t GetSize() const { return m_Entries.size(); }

	private:
		struct Entry
		{
			Obj8Data data;
			std::string error;			/* Set when the piece can't be used */
		};

		std::map<std::string, Entry> m_Entries;
	};

	/**
	 * @brief Merges a laid out sign's pieces into one static OBJ8 object, which WriteObj8 writes and ParseObj8 reads
	 * back to the same object. Never throws; false and *error for an empty layout or one with errors and for pieces
	 * that can't be merged (out is then empty).
	 *
	 *  - Supports are merged only when the kit says so (support.merge); otherwise they are left out, and the caller
	 *    places each SignKitPart::Support placement of the layout as an object of its own, its piece at (x, 0, 0).
	 *
	 *  - Geometry: one vertex table, the placed pieces' vertices in layout order, front pieces moved +x, back pieces
	 *    turned 180 degrees about +y: position (px, py, pz) -> (x - px, py, -pz), normal (nx, ny, nz) -> (-nx, ny,
	 *    -nz); texture coordinates and winding are kept (a turn doesn't mirror). One index table, one batch per LOD
	 *    and draw state, its indices one TRIS range. LODs are unioned by their (near, far) distances, in the order
	 *    the pieces bring them.
	 *  - Draw state: GLOBAL_no_blend, GLOBAL_shadow_blend and GLOBAL_no_shadow, which X-Plane applies to every batch
	 *    of the piece that names them whatever its ATTR_* lines say, are folded into the draw state of each of the
	 *    piece's batches (and set on the object again when every batch of the sign has them).
	 *  - Object settings (GLOBAL_specular, GLOBAL_tint, GLOBAL_luminance, GLOBAL_cockpit_lit, TILTED, the layer groups,
	 *    ATTR_LOD_draped, BLEND_GLASS, BLEND_HASH, SUPER_ROUGHNESS, WEATHER_TRANSPARENT, SNOW_ALBEDO_LUMA): the values
	 *    most of the sign's glyphs have (the sign's content, whose settings its author tuned; without glyphs its face
	 *    pieces, else all its pieces; the first one's on a tie). A setting other pieces have otherwise is named in
	 *    out.warnings with the kinds of piece that differ (other glyphs, caps, fillers, blank pieces, frame pieces,
	 *    supports), not the pieces themselves, so the same difference reads the same on every sign of the kit (AEP:
	 *    glyphs GLOBAL_luminance 63, blank fillers 95: "... not 95 as its blank pieces have").
	 *  - Lights: every light with its LOD, placed like the vertices; a back piece's LIGHT_SPILL_CUSTOM aim turns with
	 *    it (dx and dz negated). LIGHT_CUSTOM has no aim. LIGHT_NAMED and LIGHT_PARAM on a back piece are refused:
	 *    their aim, if they have one, can't be turned.
	 *  - Textures: the kit's own (kit.textures) when it names them, the pieces' texture and material lines ignored.
	 *    Otherwise every path a piece names (TEXTURE, TEXTURE_LIT, the normal map, ...) is resolved from the piece's
	 *    folder to the kit folder; with the normal map's ratio and kind, NORMAL_METALNESS, NORMAL_TRANSLUCENCY and
	 *    TEXTURE_TERRAIN's scale that is the piece's texture set, which must be the same for every piece that draws
	 *    something (paths compared case-insensitively; the first such piece's spelling is kept), and a path outside
	 *    the kit folder is refused. Either way the object's paths are relative to the kit folder: an OBJ written at
	 *    the kit's root (a private asset "<kit folder>/<name>.obj", or a copy beside the kit's textures at the same
	 *    relative paths) finds them.
	 *  - Pieces without geometry or lights take no part in the texture and settings checks.
	 */
	bool BuildKitSignObject(const SignKit &kit, const SignKitLayout &layout, SignKitPieceCache &cache, Obj8Data &out,
		std::string *error = nullptr);

	// -------------------------------------------------------
	// Flat views (the SIGN EDITOR's front and back elevations)

	/**
	 * A laid out kit sign seen straight on, without perspective, from in front (looking along -z at its front face)
	 * and from behind (the sign turned 180 degrees about +y, looking at its back face). View coordinates are metres:
	 * x to the viewer's right (the front view's x is the sign's x, the back view's is -x, so both faces read left to
	 * right and nothing is mirrored), y up from the ground the sign stands on (the pieces' own y).
	 *
	 * Each view keeps the triangles of every placed piece (supports and frame included; draped and disabled batches
	 * left out) that face its viewer: OBJ8's front faces are clockwise as their viewer sees them, and a batch drawn
	 * with ATTR_no_cull shows both sides. Each piece draws its nearest LOD (the one with the smallest near distance,
	 * plus geometry outside any LOD). Triangles are sorted far to near (by their mean depth, layout order kept on a
	 * tie), so painting them in order hides what is behind.
	 */

	/* @brief A triangle of a flat view: corners in view metres, texture coordinates as the piece has them. */
	struct SignKitViewTriangle
	{
		float x[3] = { 0.0f, 0.0f, 0.0f };
		float y[3] = { 0.0f, 0.0f, 0.0f };
		float s[3] = { 0.0f, 0.0f, 0.0f };
		float t[3] = { 0.0f, 0.0f, 0.0f };
		float depth = 0.0f;				/* Mean distance towards the viewer (larger is nearer) */
		SignKitPart part = SignKitPart::Face;
		int glyph = -1;					/* Its placement's glyph (SignKitPlacement::glyph) */
		bool backPiece = false;			/* Its placement is a back face piece (SignKitPlacement::back) */
	};

	/* @brief Where a glyph's piece is in a view: x0 to x1 the width it advances the layout by, y0 to y1 its art's. */
	struct SignKitGlyphSpan
	{
		size_t glyph = 0;				/* Index in that face's glyphs */
		float x0 = 0.0f;
		float x1 = 0.0f;
		float y0 = 0.0f;				/* Its triangles in that view (the face's when it shows none) */
		float y1 = 0.0f;
	};

	/* @brief One flat view of a kit sign. */
	struct SignKitView
	{
		std::vector<SignKitViewTriangle> triangles;	/* Far to near */
		std::vector<SignKitGlyphSpan> glyphs;	/* The glyphs of the face it shows, left to right (reading order) */
		float faceX0 = 0.0f;			/* The face pieces it shows (their widths in x, their triangles in y) */
		float faceX1 = 0.0f;
		float faceY0 = 0.0f;
		float faceY1 = 0.0f;
	};

	/* @brief A kit sign's two flat views. */
	struct SignKitElevation
	{
		SignKitView front;
		SignKitView back;
		float minX = 0.0f;				/* Every triangle of both views (0 when there are none) */
		float maxX = 0.0f;
		float minY = 0.0f;
		float maxY = 0.0f;
		std::string texture;			/* The day texture the triangles' (s, t) are in, relative to the kit folder:
										   the kit's (SignKitTextures::day), else the first drawing piece's; "" none */
		std::vector<std::string> errors;	/* Pieces that couldn't be read (they are left out) */
	};

	/**
	 * @brief Both flat views of a laid out kit sign (see above), its pieces read through the cache. Never throws; a
	 * layout with errors gives none (with an error), a piece that can't be read is left out (with an error).
	 */
	SignKitElevation BuildKitSignElevation(const SignKit &kit, const SignKitLayout &layout, SignKitPieceCache &cache);
}

// -------------------------------------------------------
