// Maps provider failures to fixed reason names shared with translation/Failure.h.
// Provider messages are never kept: they can quote captions or account details.
const codes = {
  usage_limit: ["subscription_sharing_usage_limit_exceeded", "insufficient_quota", "credit_balance_exhausted",
    "organization_spend_limit_exceeded", "project_spend_limit_exceeded", "organization_usage_limit_exceeded"],
  rate_limit: ["rate_limit_exceeded", "slow_down"],
  auth: ["subscription_sharing_invalid_user", "invalid_grant", "invalid_client", "invalid_refresh_token", "token_expired",
    "refresh_token_expired", "refresh_token_invalidated", "refresh_token_reused"],
  permission: ["subscription_sharing_user_not_eligible", "chatpass_v2_scope_not_authorized",
    "chatpass_v2_invalid_authorization_context"],
  model: ["model_not_found"],
  request: ["subscription_sharing_unsupported_capability", "subscription_sharing_route_not_supported",
    "unsupported_parameter"],
  refused: ["content_filter", "invalid_prompt", "bio_policy", "misalignment_policy_violation"],
  unavailable: ["subscription_sharing_usage_unavailable", "server_error", "server_is_overloaded"]
};
const reasons = new Map(Object.entries(codes).flatMap(([reason, list]) => list.map(code => [code, reason])));
const identifier = value => typeof value === "string" && /^[a-z][a-z0-9_.[\]]{0,63}$/.test(value) ? value : undefined;

export function failure(reason, detail = {}) {
  return Object.assign(new Error("ChatGPT request failed"), {reason, ...detail});
}

// Accepts Responses errors, OAuth errors ({error:"invalid_grant"}) and stream events.
export function errorDetail(body) {
  const error = body?.response?.error ?? body?.error ?? body;
  if (typeof error === "string") return {code:identifier(error)};
  return {code:identifier(error?.code) ?? identifier(error?.type), param:identifier(error?.param)};
}

export function eventFailure(event) {
  if (event.type === "response.incomplete") {
    const code = identifier(event.response?.incomplete_details?.reason);
    return failure(reasons.get(code) ?? "incomplete", {code});
  }
  const {code, param} = errorDetail(event);
  return failure(classify({code, param}, "unavailable"), {code, param});
}

export function classify(error, fallback = "invalid_response") {
  if (error.reason) return error.reason;
  if (error.name === "TimeoutError" || error.name === "AbortError") return "timeout";
  if (error.param === "model") return "model";
  if (reasons.has(error.code)) return reasons.get(error.code);
  const {status} = error;
  if (status === 401) return "auth";
  if (status === 403) return "permission";
  if (status === 404) return "model";
  if (status === 429) return "rate_limit";
  if (status >= 500) return "unavailable";
  if (status >= 400) return "request";
  // Node reports connection failures as TypeError with a system error as its cause.
  if (error instanceof TypeError && error.cause) return "network";
  return fallback;
}

// A rejected refresh or a missing scope needs a new sign-in, whatever its status.
export function refreshFailure(error) {
  const reason = classify(error, "auth");
  return Object.assign(error, {reason:["request", "permission", "model"].includes(reason) ? "auth" : reason});
}

// The plan API documents no reset time, so probe again after five minutes.
export function pauseSeconds(reason, retryAfter) {
  if (reason === "usage_limit") return Math.min(3600, Math.max(5, retryAfter || 300));
  if (reason === "rate_limit") return Math.min(300, Math.max(1, retryAfter || 5));
}

export function describe(reason, error) {
  return ["reason=" + reason, ...["status", "code", "param"].map(key =>
    (key === "status" ? Number.isInteger(error[key]) : identifier(error[key])) ? key + "=" + error[key] : "")]
    .filter(Boolean).join(" ");
}
