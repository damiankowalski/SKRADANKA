"""Polish to English for the prompts (the models understand English far better). Online, the owner's choice
(2026-12-06): the description goes to Google Translate's public endpoint; nothing else leaves the Mac. The English
text is always editable on the page, and the studio works without a network (the English is then typed by hand)."""

from __future__ import annotations

import json
import urllib.error
import urllib.parse
import urllib.request

ENDPOINT = "https://translate.googleapis.com/translate_a/single"
_CACHE: dict[str, str] = {}


class TranslationError(RuntimeError):
    pass


def parse_response(body: str) -> str:
    """The translated text from the endpoint's answer: [[["Hello", "Cześć", ...], ...], ...]."""
    try:
        data = json.loads(body)
        return "".join(part[0] for part in data[0] if part and part[0]).strip()
    except (ValueError, TypeError, IndexError, KeyError) as error:
        raise TranslationError(f"nieoczekiwana odpowiedź tłumacza: {error}") from error


def translate_pl_en(text: str, opener=urllib.request.urlopen, timeout: float = 8.0) -> str:
    text = (text or "").strip()
    if not text:
        return ""
    if text in _CACHE:
        return _CACHE[text]
    # POST: the description goes in the body, not in the address.
    query = urllib.parse.urlencode({"client": "gtx", "sl": "pl", "tl": "en", "dt": "t"})
    body = urllib.parse.urlencode({"q": text}).encode("utf-8")
    request = urllib.request.Request(f"{ENDPOINT}?{query}", data=body, method="POST",
                                     headers={"Content-Type": "application/x-www-form-urlencoded;charset=UTF-8",
                                              "User-Agent": "Mozilla/5.0"})
    try:
        with opener(request, timeout=timeout) as response:
            result = parse_response(response.read().decode("utf-8"))
    except (urllib.error.URLError, TimeoutError, OSError) as error:
        raise TranslationError(f"tłumaczenie niedostępne ({error}): wpisz opis po angielsku") from error
    if not result:
        raise TranslationError("tłumacz zwrócił pusty tekst: wpisz opis po angielsku")
    _CACHE[text] = result
    return result
