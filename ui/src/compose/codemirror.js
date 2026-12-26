/* CodeMirror 6 behind SunEditor's CodeMirror 5 hook. The document is text. */

import { html } from "@codemirror/lang-html";
import { defaultHighlightStyle, syntaxHighlighting } from "@codemirror/language";
import { Compartment, EditorState } from "@codemirror/state";
import { EditorView, highlightActiveLineGutter, lineNumbers } from "@codemirror/view";
import { attachScrollbar } from "../common/scrollbar.js";

export function codeMirrorAdapter() {
  return {
    fromTextArea(textarea) {
      const parent = textarea.parentNode;
      const editable = new Compartment();
      const view = new EditorView({
        parent,
        state: EditorState.create({
          doc: textarea.value || "",
          extensions: [
            html(),
            lineNumbers(),
            highlightActiveLineGutter(),
            syntaxHighlighting(defaultHighlightStyle, { fallback: true }),
            EditorView.lineWrapping,
            editable.of(EditorView.editable.of(true)),
            EditorView.theme({
              "&": {
                height: "100%",
                backgroundColor: "transparent",
              },
              "&.cm-focused": {
                outline: "none",
              },
              ".cm-gutters": {
                backgroundColor: "#1a1a1a",
                color: "#8a8a8a",
                border: "none",
              },
              ".cm-activeLineGutter": {
                backgroundColor: "#242424",
                color: "#e8e8e8",
              },
            }),
            EditorView.updateListener.of(() => {
              textarea.value = view.state.doc.toString();
            }),
          ],
        }),
      });
      view.dom.classList.add("se-code-viewer-mirror");
      const scroller = view.dom.querySelector(".cm-scroller");
      if (scroller) {
        attachScrollbar(scroller);
      }
      return {
        display: { wrapper: view.dom },
        getDoc() {
          return {
            setValue(value) {
              const next = typeof value === "string" ? value : "";
              view.dispatch({
                changes: { from: 0, to: view.state.doc.length, insert: next },
              });
              textarea.value = next;
            },
            getValue() {
              return view.state.doc.toString();
            },
          };
        },
        setOption(name, value) {
          if (name !== "readOnly") {
            return;
          }
          view.dispatch({
            effects: editable.reconfigure(EditorView.editable.of(!value)),
          });
        },
        refresh() {
          view.requestMeasure();
        },
      };
    },
  };
}
