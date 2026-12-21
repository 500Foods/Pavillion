/* Header tab language. CodeMirror has no RFC 822 mode. The RFC block uses
   mbox. After the blank line, the MIME wrapper is JSON. */

import { StreamLanguage } from "@codemirror/language";
import { jsonLanguage } from "@codemirror/lang-json";
import { mbox } from "@codemirror/legacy-modes/mode/mbox";

export { jsonLanguage };

function jsonToken(stream) {
  if (stream.eatSpace()) {
    return null;
  }
  if (stream.match(/^"(?:[^\\"]|\\.)*"/)) {
    return "string";
  }
  if (stream.match(/^-?(?:0|[1-9]\d*)(?:\.\d+)?(?:[eE][+-]?\d+)?/)) {
    return "number";
  }
  if (stream.match(/^(?:true|false|null)\b/)) {
    return "atom";
  }
  if (stream.match(/^[{}\[\],:]/)) {
    return "punctuation";
  }
  stream.next();
  return null;
}

export function headerParser() {
  return {
    name: "pav-mail-header",
    startState() {
      return { json: false, mail: mbox.startState() };
    },
    copyState(state) {
      return {
        json: state.json === true,
        mail: {
          inSeparator: state.mail.inSeparator,
          inHeader: state.mail.inHeader,
          emailPermitted: state.mail.emailPermitted,
          header: state.mail.header,
          inHeaders: state.mail.inHeaders,
        },
      };
    },
    token(stream, state) {
      if (!state.json) {
        if (stream.sol() && stream.eol()) {
          state.json = true;
          stream.skipToEnd();
          return null;
        }
        return mbox.token(stream, state.mail);
      }
      return jsonToken(stream);
    },
    blankLine(state) {
      if (!state.json) {
        if (typeof mbox.blankLine === "function") {
          mbox.blankLine(state.mail);
        }
        state.json = true;
      }
    },
  };
}

export function headerLanguage() {
  return StreamLanguage.define(headerParser());
}
