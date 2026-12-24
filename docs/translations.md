# Translations

An app's texts lie in a `locales` folder beside its `vein.conf`. The build reads them into the app, and package `i18n`
shows them in the user's language.

```blood
pub enum Msg { Words(i18n.News), .. }
pub struct State { words: i18n.Words = i18n.Words.new(), .. }

pub fn view(s: State, mut v: vein.View<Msg>) {
    i18n.listen(mut v) { n => .Words(n) }
    v.text(s.words.t("hello"), vein.Style {})
    i18n.text(mut v, s.words, "messages.hello", [i18n.arg("name", s.name)], vein.Style {})
}

pub fn on(mut s: State, move msg: Msg, mut c: vein.Cmds<Msg>) {
    match move msg { .Words(n) => s.words.hear(move n), .. }
}
```

`package.blood` needs `Dep { name: "i18n", allow_ffi: true }`. The texts and the user's languages arrive before anything
is on screen.

## Files

They are those of [rust-i18n](https://github.com/longbridge/rust-i18n), in YAML, JSON or TOML, in `locales` and its
subfolders. Keys that nest are joined with dots. A file is for one language, which its name ends with:

```yaml
# locales/de.yml, or locales/shop.de.yml
hello: Hallo
messages:
  hello: Hallo, %{name}!
```

or for all of them:

```yaml
# locales/app.yml
_version: 2
messages.hello:
  en: Hello, %{name}!
  de: Hallo, %{name}!
```

Several files of a language are one; of a key that is in two, the later file by name counts. The build stops, with the file
and the line, at a file that does not parse, a list where a text should be, and what is no language. It also stops at a
key written out in `t`, `t_in`, `fill` or `i18n.text` that no language has. `find` is for keys that may be missing, such as
those of texts added later. A key that is not written out there, but picked by an `if` or put together, is not looked for.

## Reading

| | |
|---|---|
| `w.t(key)` | the text, without copying it |
| `w.t_in("ja", key)` | in another language |
| `w.find("ja", key)` | the same, or `.None` |
| `w.fill(key, [i18n.arg("name", n), i18n.num("count", 3)])` | with each `%{name}` filled in, as a new `str` |
| `i18n.text(mut v, w, key, args, style)` | `v.text` of that, without one |
| `w.language`, `w.languages` | the language shown, and all there are, sorted |
| `w.locale` | for `base.marks_of`, so that numbers follow |

A text the language lacks comes from the language without its last part (`zh-Hant-TW`, `zh-Hant`, `zh`), then from English.
A key that no language has shows as it is.

## Numbers of things

A text that changes with a number has its forms under its key, by the names
[CLDR](https://cldr.unicode.org/index/cldr-spec/plural-rules) gives them: `zero`, `one`, `two`, `few`, `many` and
`other`. A language writes the forms it has, and only those:

```yaml
# locales/app.yml, _version: 2
cart.items:
  en:
    one: "%{count} item in your cart"
    other: "%{count} items in your cart"
  ru:
    one: "%{count} товар в корзине"
    few: "%{count} товара в корзине"
    many: "%{count} товаров в корзине"
    other: "%{count} товара в корзине"
  zh-CN: 购物车中有 %{count} 件商品
```

In a file of one language the forms are keys under the text, `items: { one: .., other: .. }`, and the same in JSON,
also in `add_json`. `fill` and `i18n.text` pick the form of the number given as `i18n.num("count", n)`, or of the first
number when none is called `count`, by the rules of the language shown: Russian `few` for 3, Arabic `many` for 11,
French `one` for 0. A form the language lacks is its `other`; one without forms, such as the Chinese above, is the
same for every number. `t` and `find` read `other`. `i18n.form_of(language, n)` says which form a number takes, an
index into `i18n.FORMS`.

## The language

It is the first of the user's languages that the app has, itself or a shorter form; else English. `i18n.set_language(mut
c, "de")` shows another one, and `""` follows the user again. With it go `Words`, `system.on_locale`, dates asked for with
`base.ask_date_words(mut c, "", ..)`, the system's date pickers, and views with `dir: .User` (see
[direction.md](direction.md)). The choice lasts while the app runs: save it, and set it again in `init`.

`w.add("fr", [("hello", "Bonjour")])` and `w.add_json(bytes)` add texts while the app runs, a language pack from a server
for example. They go before those of the build.

The bundle names the app's languages to the system, which then writes its own words in the app, such as the menu of
selected text, in the one the user reads. On iOS those written right to left are
among them: the system's words come in them too, and Settings offers them for the app, while the app itself runs as its
views say (`dir`, [direction.md](direction.md)). On the Mac, and in an app inside another (`vein library`), they are left
out, because the system would turn the window and its controls by itself: there its own words are English.

## Vein's own words

What Vein writes by itself follows the language the app shows: the Mac's standard menus, the items of roles without a
title of the app's (`desktop.Menu.role`) and `settings`, also in the Dock's menu and those of status items, Open Link and
Copy Link, the sidebar's button in a toolbar, what screen readers hear for the grip of a block, a checkbox and states
UIKit has no property for, and why an update failed. Vein has them in English, Japanese, Simplified and Traditional
Chinese, Korean, German, French, Spanish, Portuguese, Russian and Italian, in the words the system uses; other languages
show English. Errors that mean the app or its feed is set up wrong, such as a feed that is not signed, stay English. A language the app has no texts in is not used, so that its
menus and its content agree, and an app without `locales` stays English. A title of the app's always wins.

Menus are found by what they are: `View.command("Edit", ..)` adds to the Edit menu in every language, and so do
`"File"`, `"Window"` and `"Help"`.

The controls of `base` say some words by themselves, to screen readers or on screen. Where a control takes none of its
own, they are in `base.Says`, one value for all of them, English by default. Fill it from the texts once and give it to
each control as `says` in its look, or to `menu_item_with` and `choice_with` for the space bar in their shortcuts:

```blood
let says = base.Says { copy_code: s.words.t("copy_code"), copied: s.words.t("copied"), previous: s.words.t("previous") }
base.pagination(mut v, "pages", s.words.t("pages"), base.Pagination { says }, s.page, 9, { p => .Page(p) }) { .. }
```
