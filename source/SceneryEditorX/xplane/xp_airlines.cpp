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
 * xp_airlines.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_airlines.h"
#include <algorithm>
#include <iterator>
#include <map>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		/** @brief The codes X-Plane 12's default airports list and its library has aircraft of, sorted: three letters and a space each. */
		constexpr std::string_view KNOWN =
			"aaa aac aaf aal aar aaw aax aay abc abd abl abp abs abw abx aby aca aci acn adb ado adr aea aed aee ael aer aey aez afc afl afr afv agu ahk ahu ahx ahy "
			"aib aic aie aij aio aiq aiz ajt aka akt akx ala alg alk amc ame amf amq amr amu amx ana ane ang anh ano anq ans ant anx any anz apg apj apk ara arg arl "
			"arr aru asa ash asl asq asv asy atc atn atp aua aui aul aur aut ava avn avr awc awe awg awi awk awq awt axb axm axu aza azg azi azm azn azq azu azv azw "
			"baa bal bav baw bci bcs bcy bda bee bel ber bet bff bfn bga bhl bhs bla blx bmi bmr bms bnz boe bos bov box bpa bqp bru brx bsp bti btk btq buc bvn bvt "
			"bwa bxh bxi bzh cad cag cai cal cao cap cbf cbg cbj cca ccd ccm cdc cdg ceb ces cfc cfe cfg cfr cfs cfv cgh cgn cgp cgz chb chh chn chr chx cib cin cjt "
			"cjx ckj ckk cks clg clh clx cmp cmq cna cnf cno cns cnv cnw coa cpa cpz cqh crc crg crk crl crq csa csb csc csh csn css csz ctn ctv ctz cua cuh cva cvn "
			"cwa cwc cxa cxi cxp cyf cyh cyz daa dac dah dal dam dan dav dax dcs dfm dhk dhl dhs dhx dia djt dkh dla dlh dlx doj dsm dsr dta dth dtr dua dwt dxh eai "
			"eco edq edr edv edw efy egf ein eja eju elb ell ely ent eny epa esf esr etd eth eva eve evy ewe ewg exg exs exv ezd eze ezj ezs ezy fab fad fag fah fat "
			"fbu fbz fcm fda fdb fdk fdo fdr fdx fdy fed feg fei ffm fft fgn fhy fia fin fji fjr fle flg fli fpo fsf fsw ftr ftt fwi fxi fza gaf gal gba gbe gbg gcr "
			"gdc gec gel ger gfa ggm ggn ghb gia gjs gla glf glo glr gma gmi gmt goa gol gow gpd grl gsw gti guy gwi gwl gzp haf hag hal hbh hda hdk hex hgb hkg hkh "
			"hkr hna hnd hop hur hvn hwa hxa hyd hym hys iaa iad iaf iam iaw ibb ibe ibk ibs ibu ibx ice icg icm icv igo inc ios ira irc irm iro isa isk isr iss ita "
			"ity ive iye izg jac jae jaf jai jal jap jat jbl jbu jcc jea jef jes jex jfa jhs jia jja jjp jlj jma jna joc jsa jst jsx jta jtd jte jtg jwd jyh jza jzr "
			"kac kal kap kay kem ken kfa kis kkk klc klm kma kna kne kor kqa krc ktk kzr lae lan lao lap lat lav lbt lco lcp lct lda lde ldm lfn lgl lgo lhd lia lke "
			"lkn llc llm llp llr lmp lni lnj lnk lof log lot lpa lpe lpr lpv lro lrs lux lvl lxj lxp lym lzb mac mai mal mas mau mav max may mbi mcj mda mdg mea mev "
			"mfx mld mmd mng mon mpe mra mrj msa msc mse msr msx mtl mtn mxa mxd mxy myu mzn naa nas nax nbt nca ncb ncr nct nga nhv nin nks nla nlu nly nma nns nok "
			"nos noz nrl nrs nse nss nsz nta nth ntr nwa nwk nws nyx oae oal oao oaw ocn oey ofd ohy oka oly oma oms ons orc ozw paf pak pal pam pbd pbn pco pdt pev "
			"pfy pga pgt pgy pia plr png poe prm psc pst ptc ptk pvn pwd qac qaf qaz qda qfa qfe qfk qje qle qlf qlk qnk qnz qqe qsm qtr qxe raf ram rba rea reu rex "
			"rgn rja rla rlh rlk rlu rml rna ron rot rou rpa rrr rsf ruk rus rvf rvp rwd rxa rya ryn ryr rys ryt rzo saa saq sas sav sbi sbm sbs scx sdg sdm sdr seh "
			"sej sey sfj sfr shq sht shu sia sil sin sja sjv sjx sjy skk skp sku skv skw skx sky sld sli slk slq sly smm smr sna snf snj soa sol som spa sqc sqp sqs "
			"srk srr sst sta stb stk stu sud suf sui sus sva svr swa swd swg swn swq swr swt swu sxs sya syn syr tai tam tao tap tar tax tay tba tbm tbw tcf tcx tdr "
			"tfl tfr tgn tgw tgz tha thd the thg thy tjk tjt tkj tlm tmg tmn tmw tnt tnu tnv toj tok tol tom tpa tpc tps tra trk trp tsc ttw tua tui tum tvf tvl tvp "
			"tvs twb twi tyr tzk uaa uae uaf ual uas uax uca uea uia ujc ulx ups urf urj uro usa usn uta utn uty uzb vbb vbw vcv vfc vgo vif vir viv vjc vjt vkg vlc "
			"vlg vlt vnl voe voi vol vos vox voz vre vsv vta vti vtl vue vxp wal wan waz wba wen wew wfl wia wif wig wja wlc wml wmt won wow wrc wst wsw wtf wup www "
			"wzz xar xax xca xme xms xsr xua xxx yma ymf yzr zar zby zmb ";

		constexpr size_t KNOWN_WIDTH = 4;
		static_assert(KNOWN.size() % KNOWN_WIDTH == 0);
		static_assert([]
		{
			for (size_t i = KNOWN_WIDTH; i < KNOWN.size(); i += KNOWN_WIDTH)
			{
				if (KNOWN.substr(i - KNOWN_WIDTH, KNOWN_WIDTH) >= KNOWN.substr(i, KNOWN_WIDTH))
					return false;
			}
			return true;
		}(), "IsKnownAirline() looks codes up by halves: keep them in order, each once");

		/** @brief IATA codes of well-known airlines with their ICAO codes. */
		constexpr std::pair<std::string_view, std::string_view> IATA[] = {
			{ "3u", "csc" }, { "5x", "ups" }, { "5y", "gti" }, { "6e", "igo" }, { "9e", "edv" }, { "9w", "jai" }, { "a3", "aee" }, { "a5", "hop" }, { "aa", "aal" },
			{ "ac", "aca" }, { "af", "afr" }, { "ai", "aic" }, { "am", "amx" }, { "as", "asa" }, { "av", "ava" }, { "ay", "fin" }, { "az", "aza" }, { "b6", "jbu" },
			{ "ba", "baw" }, { "br", "eva" }, { "bt", "bti" }, { "c5", "uca" }, { "ca", "cca" }, { "ci", "cal" }, { "cm", "cmp" }, { "cx", "cpa" }, { "cz", "csn" },
			{ "d0", "dhk" }, { "d8", "ibk" }, { "dl", "dal" }, { "dy", "nax" }, { "ei", "ein" }, { "ek", "uae" }, { "et", "eth" }, { "ew", "ewg" }, { "ey", "etd" },
			{ "f9", "fft" }, { "fi", "ice" }, { "fr", "ryr" }, { "fx", "fdx" }, { "g3", "glo" }, { "g4", "aay" }, { "ga", "gia" }, { "gf", "gfa" }, { "ha", "hal" },
			{ "hu", "chh" }, { "ib", "ibe" }, { "jl", "jal" }, { "jq", "jst" }, { "ju", "asl" }, { "ke", "kal" }, { "kl", "klm" }, { "kq", "kqa" }, { "la", "lan" },
			{ "lh", "dlh" }, { "lo", "lot" }, { "ls", "exs" }, { "lx", "swr" }, { "ly", "ely" }, { "mf", "cxa" }, { "mh", "mas" }, { "ms", "msr" }, { "mu", "ces" },
			{ "nh", "ana" }, { "nk", "nks" }, { "nz", "anz" }, { "oh", "jia" }, { "ok", "csa" }, { "oo", "skw" }, { "os", "aua" }, { "oz", "aar" }, { "pc", "pgt" },
			{ "pr", "pal" }, { "ps", "aui" }, { "qf", "qfa" }, { "qr", "qtr" }, { "qx", "qxe" }, { "rj", "rja" }, { "ro", "rot" }, { "s7", "sbi" }, { "sa", "saa" },
			{ "sk", "sas" }, { "sn", "bel" }, { "sq", "sia" }, { "su", "afl" }, { "sv", "sva" }, { "sy", "scx" }, { "tg", "tha" }, { "tk", "thy" }, { "to", "tvf" },
			{ "tp", "tap" }, { "tr", "tgw" }, { "ts", "tsc" }, { "u2", "ezy" }, { "ua", "ual" }, { "ul", "alk" }, { "ux", "aea" }, { "vn", "hvn" }, { "vs", "vir" },
			{ "vy", "vlg" }, { "w6", "wzz" }, { "wf", "wif" }, { "wn", "swa" }, { "ws", "wja" }, { "yv", "ash" }, { "yx", "rpa" }, { "zh", "csz" },
		};

		constexpr std::string_view SPACES = " \t\r\n";

		std::string ToLower(const std::string_view text)
		{
			std::string lower(text);
			for (char &c : lower)
				c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
			return lower;
		}

		/** @brief True when one letter changed, added or left out, or two next to each other swapped, make one word the other. */
		bool IsNearMiss(const std::string_view a, const std::string_view b)
		{
			const std::string_view shorter = a.size() < b.size() ? a : b, longer = a.size() < b.size() ? b : a;
			if (a == b || longer.size() - shorter.size() > 1)
				return false;
			const size_t at = static_cast<size_t>(std::mismatch(shorter.begin(), shorter.end(), longer.begin()).first - shorter.begin());
			if (shorter.size() < longer.size())
				return shorter.substr(at) == longer.substr(at + 1);
			return a.substr(at + 1) == b.substr(at + 1) ||
				(at + 1 < a.size() && a[at] == b[at + 1] && a[at + 1] == b[at] && a.substr(at + 2) == b.substr(at + 2));
		}
	}

	std::vector<std::string_view> SplitAirlines(const std::string_view text)
	{
		std::vector<std::string_view> words;
		for (size_t start = text.find_first_not_of(SPACES); start != std::string_view::npos;)
		{
			const size_t end = std::min(text.find_first_of(SPACES, start), text.size());
			words.push_back(text.substr(start, end - start));
			start = text.find_first_not_of(SPACES, end);
		}
		return words;
	}

	std::vector<std::string> GetAirlineCodes(const std::string_view text)
	{
		std::vector<std::string> codes;
		for (const std::string_view word : SplitAirlines(text))
		{
			if (std::string code = ToLower(word); std::find(codes.begin(), codes.end(), code) == codes.end())
				codes.push_back(std::move(code));
		}
		return codes;
	}

	std::string CapitalizeAirline(const std::string_view code)
	{
		std::string text(code);
		for (char &c : text)
			c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
		return text;
	}

	std::vector<AirportAirline> GetAirlines(const AptAirport &airport)
	{
		std::map<std::string, AirportAirline> found;
		for (size_t i = 0; i < airport.startups.size(); ++i)
		{
			const AptStartup &startup = airport.startups[i];
			if (!startup.hasMetadata)
				continue;
			for (std::string &code : GetAirlineCodes(startup.airlines))
			{
				AirportAirline &airline = found[code];
				airline.code = std::move(code);
				airline.rampStarts.push_back(static_cast<uint32_t>(i));
				if (const int size = GetWidthClass(startup.widthCode); size >= 0)
					++airline.sizes[static_cast<size_t>(size)];
				auto operation = std::find_if(airline.operations.begin(), airline.operations.end(), [&](const auto &other) { return other.first == startup.operationType; });
				if (operation == airline.operations.end())
					operation = airline.operations.insert(operation, { startup.operationType, 0 });
				++operation->second;
			}
		}
		std::vector<AirportAirline> airlines;
		for (auto &[code, airline] : found)
		{
			std::stable_sort(airline.operations.begin(), airline.operations.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
			airlines.push_back(std::move(airline));
		}
		std::stable_sort(airlines.begin(), airlines.end(), [](const AirportAirline &a, const AirportAirline &b) { return a.rampStarts.size() > b.rampStarts.size(); });
		return airlines;
	}

	bool IsKnownAirline(const std::string_view code)
	{
		if (code.size() != KNOWN_WIDTH - 1)
			return false;
		size_t first = 0, last = KNOWN.size() / KNOWN_WIDTH;
		while (first < last)
		{
			const size_t middle = (first + last) / 2;
			const std::string_view known = KNOWN.substr(middle * KNOWN_WIDTH, KNOWN_WIDTH - 1);
			if (known == code)
				return true;
			(known < code ? first : last) = known < code ? middle + 1 : middle;
		}
		return false;
	}

	std::string_view GetIcaoAirline(const std::string_view iata)
	{
		const auto known = std::find_if(std::begin(IATA), std::end(IATA), [&](const auto &pair) { return pair.first == iata; });
		return known != std::end(IATA) ? known->second : std::string_view();
	}

	std::string SuggestAirline(const std::string_view code, const std::vector<AirportAirline> &airlines)
	{
		if (code.empty())
			return {};
		if (const std::string_view icao = GetIcaoAirline(code); !icao.empty())
			return std::string(icao);
		const auto meant = std::find_if(airlines.begin(), airlines.end(), [&](const AirportAirline &airline) { return IsKnownAirline(airline.code) && IsNearMiss(code, airline.code); });
		return meant != airlines.end() ? meant->code : std::string();
	}
}

// -------------------------------------------------------
